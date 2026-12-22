# 架构设计与实现思路 (Architecture & Design)

本文档系统整理 Sony ILCE-7RM3（α7R III，固件版本 **v3.10 / `CX62001_CN2`**）纯内存拓展菜单（`a7r3-ram-extension-menu`）的整体架构、注入流程、显存管线以及各核心功能模块（原生第 7 大类、触摸、双显、回放对焦、快门音效、LUT 与浮窗、屏幕校色、包围对焦、视频/H.265、UI 60fps 等）的实现思路。

---

> [!NOTE]
> **维护范围**：当前仅持续维护 Tab7（Route A1 原生第 7 大类）主线。第 3、4 节所述 MD3 自绘菜单与「认证标识」入口劫持属于**已暂停开发的归档路线**（Tag `v1.0-md3`，源码在 `src/legacy/`），仅作实现思路参考。

## 1. 总体系统架构

```mermaid
flowchart TD
    PC["宿主机 (Windows/Python)\nbuild_addon.py + deploy_ram.py\n+ a7r3_addon_console.py"] -->|"USB Service Mode\n/tmp_bt 文件读写 + shell"| SH["相机 BusyBox Shell\n(/tmp_bt 为 tmpfs)"]
    SH -->|"ptrace + 远程 mmap2/cacheflush/dlopen"| IM["主机进程 im.elf (PID=158)"]
    IM -->|"__attribute__((constructor))\n创建守护线程 native_tab7_worker"| UI["原生第 7 大类 / MD3 引擎\n(demo_native_tab7.c / demo_cert_entry.c)"]
    UI --> TAB7["原生第 7 大类扩展\n(a7r3_native_tab7.c)\nCmnViewSettingNode + PAS_MenuListTab"]
    UI --> MTOUCH["纯 RAM 菜单触摸控制\n(a7r3_menu_touch.c)\nRW vtable 跟踪 + OSAL 队列注入"]
    UI --> INP["输入接管 & EV 波轮屏蔽\n(a7r3_input.c)\nosal_rcv_msg_tmo GOT + InfraInput"]
    UI --> HUD["水平仪+直方图同显 V2\n(a7r3_dual_hud.c + a7r3_disp_state.c)\ngetResID + UserGetLayoutMode + LkmGetLayoutMode"]
    UI --> LVW["实时示波器 + 音量条避让\n(a7r3_lv_wave.c + a7r3_audio_pos.c)\n640px UYVY + VDF 同步 + ACT_AudioLevelMeter"]
    UI --> PB["相册对焦点显示\n(a7r3_pb_focus.c)\nFeaCore + PlayStillSingle + ViewSinglePb"]
    UI --> SFX["电子快门自定义音效\n(a7r3_shutter_sfx.c)\nObjStillRecorder + PrFILE2 + ADF 异步发声"]
    UI --> LUT["自定义 LUT 与 1/4 屏浮窗\n(a7r3_lut.c + a7r3_lut_view.c + a7r3_kmod.c)\nZPLOOK01/ZVLOOK01 + a7r3_fl4.ko 双 Bank Ping-Pong ABI v2"]
    UI --> DCAL["机背屏幕校色\n(a7r3_display_cal.c)\nVPH 输出 3x3 CCM + 实时浮窗 + SD 持久化"]
    UI --> MISC["拍摄/视频增强\n(a7r3_focus_bracket.c / a7r3_video_mod.c / a7r3_hevc_mux.c)\n(a7r3_perf_fix.c / a7r3_bulb14.c / a7r3_aspect43.c / a7r3_wifi5g.c)"]
    UI -.->|"可选 v1.0-md3 路线"| FB["显存管线与 MD3 卡片\n(a7r3_fb.c + a7r3_entry_cert.c)"]
```

### 纯 RAM 运行与安全边界

1. **存储零写入**：所有部署的 `.so`、远程辅助 ELF（`sdk_show_hex`、`sdk_mem_writer`、`sdk_mmap`、`sdk_cflush`、`sdk_dlopen`、`sdk_munmap`）、门控文件（`/tmp_bt/addon_arm`、`/tmp_bt/addon_open`、`/tmp_bt/addon_quit`）及日志（`/tmp_bt/addon.log`）全部落在 `/tmp_bt` `tmpfs`（部署时动态扩至 `16M`）。
2. **代码段零修改**：绝不覆盖只读 `.text` 指令，全部采用以下两种安全挂钩方式：
   - **GOT 原子替换**：替换目标动态库可写 `.got` 槽位（例如 `libObj.so`、`viewUnified2.so` 中的 PLT GOT）。
   - **C++ vtable 拷贝与 `vptr` 原子切换**：将只读虚表拷贝到静态可写数组，仅修改需要截获的槽位后，原子改写对象实例的 `vptr` 指针。
3. **禁止 `dlclose()` 与单调文件名策略**：
   - `im.elf` 中的输入或工作线程可能正阻塞于被钩住的函数（如 `osal_rcv_msg_tmo`）。卸载时先还原全部 GOT/vptr 槽位与显存，再向 `osal_rcv_msg_tmo` 投递唤醒，等待工作线程安全退出，但**绝不调用 `dlclose()`**（避免代码页被卸载导致仍在退栈的线程崩溃）。
   - 若同一开机周期内热更新，[deploy_ram.py](../tools/deploy_ram.py) 会扫描 `/proc/158/maps` 自动分配新名字（`addon_ram.so` → `addon_ram_2.so` → ...），确保每次 `dlopen` 均正常执行 `constructor`。

---

## 2. 远程纯 RAM 注入管线 (`deploy_ram.py` + `build_ram_tools.py`)

1. **唤醒 Service Terminal**：通过 `Sony-PMCA-RE` (`libusb`) 检测相机处于 MSC/Senser 模式后完成认证，激活 `SonySenserCamera.setTerminalEnable(True)`。
2. **获取基址与上传**：读取 `/proc/158/maps` 定位 `libc-2.11.2.so`（`LIBC_SVC_OFF = 0x00024F78`）与 `libdl-2.11.2.so`（`dlopen = 0x00000BC9`，`dlerror = 0x00000E05`）的基址；上传 `.so` 与内存读写辅助程序。
3. **远程分配可执行跳板页**：通过 `ptrace` 控制 `im.elf` 主线程在 `LIBC_SVC_OFF` 处执行 `sys_mmap2(0, 0x10000, RWX, MAP_PRIVATE|MAP_ANONYMOUS)`。
4. **写入 ARM `dlopen` 跳板并刷新 I-Cache**：`build_dlopen_stub_bytes()` 构造调用 `dlopen(path, RTLD_NOW)` + `dlerror()` 并触发陷阱指令的机器码，`sdk_mem_writer` 写入目标地址后，远程执行 `cacheflush(0xF0002)`（ARM Linux 私有系统调用）确保指令缓存一致性。
5. **执行 `dlopen` 与回收临时页**：`sdk_dlopen` 挂载后恢复被暂停线程的所有寄存器，随后远程 `munmap` 释放跳板页。`.so` 的 `demo_cert_ctor()` 立即验证 `a7r3_comm_is_im()`（确认为 `im.elf`）与门控文件，随后 `pthread_create` 拉起后台主循环 `addon_worker`。

---

## 3. 显存管线与 Material Design 3 界面 (`a7r3_fb.c` / `a7r3_draw.c` / `a7r3_md3.c`)

### 三缓冲物理布局与映射

A7R3 v3.10 显示子系统使用三块 `640×480`、`RGBA4444`（每像素 2 字节，共计 `614,400` 字节）的物理显存，必须通过 `a7r3_open("/dev/mem", O_RDWR | O_SYNC)` 打开并用 `mmap2` 映射（不带 `O_SYNC` 会因 ARM L1/L2 Cache 滞留导致花屏、条纹与缺块）：

| 物理地址 | 名称 | 内存排列 | 行方向 |
| --- | --- | --- | --- |
| `0x202E0200` | `render` | **8×8 Morton Z-order 分块** | **上下翻转 (`yy = 479 - y`)** |
| `0x23A80000` | `flipA` | 线性行优先 (`y * 640 + x`) | 正向自上而下 |
| `0x23B16000` | `flipB` | 线性行优先 (`y * 640 + x`) | 正向自上而下 |

- 渲染流程先在 `uint16_t g_canvas[640*480]` 上完成全线性绘图，再经 `a7r3_fb_pack_frame()` 一次性同时编码为 `g_pack_linear` 与 `g_pack_morton`（[a7r3_fb.h](../src/core/a7r3_fb.h) 的 `a7r3_morton_index()`），刷新时通过 `blit32`（每循环 16 字节 + `dsb`）写入三块显存。
- 菜单打开瞬间先用 `a7r3_fb_save_native()` 预打包原厂背景，关闭菜单时可在 `< 1 ms` 内无闪烁复原原生界面。

### 抗原生画面抢占（60 条带互质采样 + `ioctl` 守卫）

即使接管了输入，原生 GPU/OSD 线程在刷新指示图标时仍可能局部覆写显存。`a7r3_fb.c` 采用双重保护：
1. **互质步长条带抽检**：全屏分 60 条带，每带 32 点抽样，步长 `BAND_STEP = 79`（与每行 `320` 个 `uint32_t` 互质），避免漏检特定列宽度的横条，并辅以工作线程每 5 ms 轮询 2 个全带的 100% 逐字巡检。
2. **`ioctl` + `SetEntry_OsdImageSizeInfo` 双同步钩子 (`libObj + 0x0121cad0` / `0x0121a504`)**：
   - 主路径挂载 `C_DataflowInfra_StdData_OSD::SetEntry_OsdImageSizeInfo`（`libObj + 0x0121a504`），在 VDF 扫描输出 `PA0`（`flipA`/`flipB`）之前 **1:1 严格同步**合成叠加层，彻底消除像素闪烁与被原厂 UI 遮挡问题；
   - 视频模式下 `SetEntry_OsdImageSizeInfo` 超过 `150 ms` 未活跃时，自动回退至 `ioctl (0xc0048211)` 混合路径。
   - `/dev/mem` 打开标志统一使用八进制 `A7R3_O_SYNC = 04010000`（`O_SYNC`）。

### MD3 UI 与交互设计 (`demo_cert_entry.c`)

- **4-bit 抗锯齿汉字字模 (`md3_demo_labels.h`)**：通过 `tools/gen_md3_assets.py`（2× 超采样 LANCZOS 下采样并裁剪透明边距）将常用中文/ASCII 文案预渲染为 4-bit 透明通道掩码，运行时仅做 `0..15` alpha 混合即可渲染出高清平滑宋体/黑体文字。
- **4×4 超采样圆角与控件**：`a7r3_md3.c` 实现圆角矩形填充/描边、多层柔和阴影（Elevation Shadow）、圆形、胶囊线段及 52×32 MD3 Switch 开关。
- **紧凑顶栏主题下拉框**：`主题: [ 靛蓝 / 琥珀 / 青绿 ]` 不占用主卡片空间，支持触摸或方向键/确认键展开与收起。
- **左下角分页控件**：支持 `1 / 2` 与 `2 / 2` 切换；第 1 页承载 4 项功能（第 4 项进入自定义快门音效二级 MD3 页面），第 2 页预留为后续拓展功能位。

---

## 4. 原生菜单入口劫持 (`a7r3_entry_cert.c`)

- 相机「设置第 7 页」原生存在一个区域隐藏条目 **CertificationLogo (`procId = 0x10f`)**（原中文文案「认证标识」，资源 ID `0x0204ecba`）。
- **激活与劫持流程**：
  1. 定位 `viewUnified2.so` 中的 `CmnViewProcessDataMgr`（guard `0x00a48b0c` / inst `0x00a48b10`）以及 `CertificationLogo` 单例（getter `0x003ec7b9`，guard `0x00a6f380` / inst `0x00a6f384`，原 vtable `0x0088d850`）。
  2. 拷贝原虚表 30 个字到 `g_cert_vt_raw[]`，替换 3 个关键虚函数槽位：
     - `+0x38` (`GRAY`): 返回 `0`（永不置灰）
     - `+0x48` (`DIS`): 返回 `0`（解除隐藏，使其在设置第 7 页可见）
     - `+0x68` (`EXEC`): 触发 `g_exec_pending = 1` 打开 MD3 拓展菜单并返回 `1`
  3. 原子替换 `libObj.so` 的 `TextSprite::SetString(unsigned res_id)` GOT 槽位（`0x0121aa9c`）：当检测到资源 ID 为 `0x0204ecba`（主标题）时，改调 `TextSprite::SetString(const char *utf8)` 传入 `"拓展菜单"`；当检测到说明/确认 ID（`0x0204ecbb` / `0x0204ecbc`）时替换为 `"打开拓展功能菜单。"`。

---

## 5. 输入接管、外部事件退让与 EV 波轮屏蔽 (`a7r3_input.c`)

- 原子替换 `libObj.so` 中的 `osal_rcv_msg_tmo` GOT 槽位（`0x0121c8c0`），在消息投递给 `im.elf` 前完成分流与清洗：
  1. **队列分流**：区分实体按键队列 `QID_INPUT_MAIN (0x007a0020)` 与触摸队列 `QID_TP_MAIN (0x007b0026)`。触摸原始坐标读取 `libObj.so + 0x012d4ebc`（`InfraTp`）内嵌标定参数实时换算为 `0..639 × 0..479`。
  2. **SPSC 无锁环形队列**：吞并开启期间的导航键（上/下/左/右/确认/MENU）和触摸边沿放入环形队列供 `addon_worker` 消费，并调用 `osal_free_msg` 释放原始消息不透传给原厂 UI。
  3. **外部事件同步退让**：若在拓展菜单打开时接收到快门释放、模式转盘、回放切换等非导航实体按键，**在 `osal_rcv_msg_tmo` 返回前同步触发 `ext_dismiss_cb`**，立即关闭菜单、复原原生显存并取消按键吞并，随后将该外部事件原封不动归还给 `im.elf`。同时放行 EVF 接近传感器/翻转屏事件（`0x708b`/`0x708f`/`0x01d5`/`0x01d6`/`0x70ef`）确保自动切换屏幕不断裂，仅触发一次防冲突重绘。
  4. **曝光补偿波轮屏蔽**：拦截 `0x70d2` / `0x70d3` 事件，并在轮询查询函数 `get_phy`（GOT `0x0121c990`）与 `get_ev`（GOT `0x0121ac2c`）中以及 `InfraInput`（`0x012d4ee8`）缓存中强制返回状态 `0`，从源头阻断物理 EV 拨盘漂移或误触。

---

## 6. 水平仪与实时直方图同显 V2 (`a7r3_dual_hud.c` + `a7r3_disp_state.c`)

原生状态下「电子水平仪」(`0x29`, mode 4) 与「实时直方图」(`0x2a`, mode 5) 互斥。为遵守零固件资源分发的合规原则，`.so` 产物**不内嵌任何 Sony 布局字节**；注入工具在部署时会从本机已合法提取的 `viewStlrec.uxc` 或已连接相机只读提取并校验 SHA-256 指纹后，生成两个带魔数与 FNV-1a-32 校验和的运行时缓存并上传至纯内存 `/tmp_bt/`：
- **`dual_hud_v2_payload.bin`**（`5,021` B，magic `DHU2`，SD 回退 `A7R3EXT\DUALHUD2.BIN`）：默认优先加载，包含 `REC29`（`0x26` 全信息 + 克隆 `0xd1153927` 直方图 + 克隆 `0xd1163927` 水平仪，`2,491` B）与 `REC2A`（`0x2a` 直方图 + 克隆 `0xd1163927` 水平仪，`2,514` B）。加载后默认开启 `g_dual_enabled = 1`（仍可由菜单 `dual_hud` 或 `CONFIG.CFG` 覆盖）。
- **`dual_hud_payload.bin`**（`2,392` B，magic `DHUD`，SD 回退 `A7R3EXT\DUALHUD.BIN`）：无 V2 载荷时的旧版回退路径（仅 `0x29` 水平仪 + 直方图）。

### V2 最终页面映射（其余页面 100% 原厂未动）
- **`0x29` (`LEVEL`, mode 4)** → 全信息（含 `M`、卡信息 `->1 JPEG ...`、常亮电池图标与 `%`、顶栏/左右竖栏/底栏）+ 数字水平仪 + 左移直方图（`x=430`）。
- **`0x2a` (`HISTOGRAM`, mode 5)** → 数字水平仪 + 左移直方图（`x=430`），无顶部/侧栏泄漏。
- **`0x26` (`WITH_INFO`) / `0x27` (`INFO_OFF`) / `0x28` (`GRAPH`) / `mode 6`（黑底大字信息页）** → 100% 原厂未动（`mode 6` 下实时波形图自动隐藏；Tab 7 开关文案为「DISP同显增强」）。

### 关键协同钩子（零 `master_camera.uxc` 槽表改写）
1. **`libObj.so` `getResID` GOT (`0x0121a5c0`) + `RecDtor` GOT (`0x0121a51c`)**：独占 `getResID` 钩子并转发给 `a7r3_disp_state_on_res(res_id)`，消除与 `a7r3_disp_state.c` 的 GOT 冲突。调用方来自 `ResourceLayoutParser`（`0x0059feca`）时，在 `g_real_mode == 4 && res == 0x02008026` 换入 `g_dual_rec29`，在 `res == 0x0200802a` 换入 `g_dual_rec2a`，并在 `~RecordPtr` 前还原原 `w0`。
2. **`viewUnified2.so` `UserGetLayoutMode` GOT (`0x008cd0fc`) & 路由虚表槽 (`0x00860434` / `0x00860174`)**：
   - `switchLcdDisp` 选型点（`0x001b1f24`）记录 `g_real_mode`，当 `mode == 4` 返回 `1` 让原厂原生创建 `LayoutST_NORMAL_WITH_INFO_LR` C++ 对象（避免对象/控件 ID 不匹配崩溃）；
   - Gate 1（`0x001ae78c`）将 `mode == 4` 映为 `5`（启用直方图）；Gate 2（`0x001ae7d8`）将 `mode == 4/5` 映为 `4`（启用水平仪）；其余 `dev == 0` 查询（排除 `0x001b1f06`）在 `mode == 4` 下返回 `1`；
   - `WITH_INFO` 路由槽（`0x00860434`，实地址 `0x0017a5e1`）在 `g_real_mode == 4` 时将直方图/水平仪路由至 `0xd1153927` / `0xd1163927` → `0x984516c0`；`HIST` 路由槽（`0x00860174`，实地址 `0x001796e9`）补加水平仪路由。
3. **`viewUnified2.so` `LkmLayoutModeMngrIF::GetLayoutMode(int dev)` GOT (`0x008ccfd0`, 实地址 `0x003e48e9`)**：修正为正确的单参数 `static` 签名（`dev` 在 `r0`），在 `g_real_mode == 4 && mode == 4 && dev == 0` 时返回 `1`，无需硬编码图标白名单即可完整显示 `M`、卡信息及全套图标。
4. **`viewUnified2.so` `LayoutableWidgetBase::setDispState` GOT (`0x008cc5fc`)**：原厂在模型属性 `0x171 == 4/5` 时会于 `t ≈ 2.7s` 经 `0x004bf7b6` / `0x004bf7d8` / `0x004bfa24` 隐藏电池图标与百分比；仅在 `g_dual_has_v2 && g_dual_enabled && g_real_mode == 4` 时跳过这 3 处 `setDispState(0)`，使电池在 `0x29` 上保持常亮。
5. **直方图左移 (`a7r3_disp_state.c`)**：对 `master_camera.uxc + 0x7cd5` 执行 2 字节 COW 补丁（`ACT_Histogram pos.x: 500 → 430`），退出时对称还原为 `500`。

---

## 7. 相册回放显示对焦点 (`a7r3_pb_focus.c`)

1. **捕获 EXIF / MakerNote 数据**：
   - 拷贝并切换 `libmpr.so` `FeaCore` 虚表（`vptr` 偏移 `0x00a0af20`）的 `SendCallback` 槽位（`+7 / +0x1c`），同时钩住 `libObj.so` 的 `PlayStillSingle` GOT（`0x0121b818`）。
   - 为每张读取的单张回放照片分配一个 `4 × 128 KB` 环形缓冲区，接收 `CB_ID_PLAY_STILL_SINGLE (0x40000022)` / `CB_ID_READ_STILL_SINGLE (0x40000085)` 附带的 EXIF 数据块。
2. **机内 TIFF / Sony MakerNote 解析器**：定位 `II*\0` / `MM\0*` TIFF 头 → IFD0 Tag `0x0112`（旋转方向 `Orientation`）与 `0x8769`（ExifIFD）→ MakerNote Tag `0x927c` → `"SONY DSC \0\0\0"` → 解析 Sony 对焦坐标 Tag `0x2027`（图像全宽高与对焦点中心 `(fx, fy)`），结合横竖屏旋转变换精确映射到 `640×480` 屏坐标。
3. **精细显示状态机**：
   - 钩住 `viewUnified2.so` `ViewSinglePb` 的 `OPEN`/`CLOSE`/`EXIT`/`DTOR` 虚表槽及 `GetDispType` GOT（`0x008cc9d4`），结合全局状态字节（`VU2_CUR_PB_BASE_OFF`、`VU2_ENLARGE_OPEN_OFF`、`VU2_MOVIE_PB_OFF`、`VU2_GROUP_PB_STAT_OFF`、`VU2_CONT_PB_GRP_OFF`）。
   - 在 **连拍组外部缩略预览**、**放大状态**、**视频回放**、**DISP 直方图/详细信息视图** 以及 **按下 MENU 打开原厂菜单** 时自动隐藏；进入连拍组内部后重新显示当前照片对应对焦点。
   - **像素级无损叠框 (`a7r3_fb_pb_box_show/hide`)**：仅记录并替换红框外框 1~2px 边缘像素的原值（最多 640 个像素点），切换照片或退出回放时精确写回原像素，不破坏原生缩略图或图像内容。

### 7.1 相册信息页二维亮度波形图 (`a7r3_pb_wave.c`)

在相册信息页（`DISP` 第一页）左下角叠加 256×128 的二维亮度波形（横轴=照片列，纵轴=亮度，格子为该列该亮度的像素数，绿色/白色渐变）。设置在「相册显示增强」二级菜单，持久化键 `pb_wave`（0 关 / 1 绿 / 2 白）。

1. **数据源（实机抓取确认）**：回放图是 UYVY 1920×1080、行距 3840 B、亮度在奇数字节，放在物理 `0x3a800000 / 0x3ac00000 / 0x3b000000` 三个 4 MB 缓冲环里（映射 16 MB，只读）。VPH 显示块（`0xF3441000` 页）里块 `+0x200` 与 `+0x500` 的 `+0x00` 控制字 bit1 与 `+0x20` 基址指示当前显示的缓冲，基址低 12 位随画幅变化，数据起点为 `基址 & ~0xfff`。横拍两块指向同一缓冲；竖拍（机身横持）时 `+0x200` 才指向真实缓冲（`+0x500` 留着旧缓冲），所以优先取 `+0x200`、再取 `+0x500`。实时取景的 UYVY 4 槽缓冲环已定位并实锤（`DMM type 0x00030700`，`0x240c5200..0x244bea00`），详见下文 **7.2 实时取景示波器套件**。
2. **照片占哪些列**：缓冲 1920 列里照片只占一部分，其余是噪点、残图或黑边，单看画面内容不可靠（例如黑天空与竖拍黑边无法区分）。因此优先用 `pb_focus` 钩住的 `PlayStillSingle` 回调里的主图信息：`main_w / main_h` 是照片真实像素（实测 3:2=7952×5304、16:9=7952×4472、APS-C 3:2=5168×3448、4:3=7072×5304），`rot` 竖拍为 3（尺寸不变）。显示宽度 = `1080 × 长边 ÷ 短边`（上限 1920，向下取 8 的倍数），横拍靠左，竖拍在 1920 列内居中（实测约 600..1320）。仅当回调尺寸不可信时才退回画面内容判断（噪点块 / 接缝 / 竖拍黑边配对）。`rot` 为 1、2 的含义未实测。
3. **叠加层**（`a7r3_fb_overlay_*`）：RGBA4444，同时写入 flipA / flipB / render 三个 OSD 缓冲（Morton 排布）；只在像素为 0、等于新像素或等于旧位图时落笔，隐藏时只清除仍等于我们像素的点。原生 GPU 用半透明混合绘制 UI，会改写叠加层像素，所以进入连拍组封面、直方图页、无信息页、菜单、`Fn` 界面前必须**同步**撤掉叠加层（`UserGetLayoutMode` 钩子里读布局对象 `+0x118`：0 信息页 / 2 直方图页 / 1 无 UI；`GetDispType` 钩子里 `t==2` 为连拍组封面）。
4. **刷新**：照片签名（128 个稀疏采样点哈希 + 回调序号）变化后等 100 ms 稳定再画；同一张每 3 s 重画一次。无 libgcc，所有除法用常量除数或移位相减。

### 7.2 实时取景示波器套件 (`a7r3_lv_wave.c`)

在拍照 / 视频实时取景左下角叠加实时监看示波器（约 12 fps，通过 `a7r3_fb_overlay_set_scaled` 写入 OSD 叠加层），设置在 Tab 7 第 4 页（`PROC_ID_EXT_LV_WAVE = 0x7f4b`），持久化键 `lv_wave`。

1. **数据源（实机验证确认）**：物理内存 `/dev/mem` 中的 `DMM type = 0x00030700`（`ext 003f..0044`，步距 `0x000cb800` 共 6 槽地址池，DMM 动态激活其中 4 槽，如 `0x240c5200 / 0x24190a00 / 0x2425c200 / 0x24327a00 / 0x243f3200 / 0x244bea00`），每槽 `0x000cb700`（`833,280 B`）。槽内包含 3 级标准 UYVY 金字塔（偶数字节 U/V，奇数字节 Y）：
   - `+0x000000`：`640×426`（3:2 有效画面，行距 `1280 B`，容器 `640×480×2 = 0x096000 B`，尾部行 `426..479` 为粉色 `U/V≈175` 填充）
   - `+0x096000`：`320×213` 半分辨率（3:2 有效画面，行距 `640 B`，容器 `320×240×2 = 0x025800 B`；16:9 为 `320×180`，4:3 为 `320×240`）
   - `+0x0bb800`：`160×106` 1/4 分辨率（`160×120×2` 容器）
2. **读取策略与自动避让**：`a7r3_lv_wave.c` 在拍照模式下优先使用 `640` 宽 full-res UYVY 金字塔（`+0x000000`，动态自适应 3:2/16:9/4:3 有效行高）；切入视频模式时 `0x00030700` 停止更新，自动无缝切换至片上 SRAM 双缓冲（`DMM type 0x80203264`，`0xFE060000 / 0xFE07FE00`）。横向位置由 `a7r3_disp_state_on_res()` 驱动自动避让：`0x26`（`WITH_INFO`）、开启 V2 时的 `0x29`（`LEVEL`）以及视频信息/图表页置 `g_left_bar = 1`（`ox = 68`，避开 `x=0..61` 左侧竖栏）；`0x27`、`0x28`（`GRAPH` 刻度条页）、`0x2a`（`HIST`）等无左栏页置 `g_left_bar = 0`（`ox = 4`，贴左）。
3. **视频音量条多实例避让 (`a7r3_audio_pos.c`)**：挂钩 `viewUnified2.so` 可写虚表槽 `0x008b2a90`（`ACT_AudioLevelMeter` slot[80]），仅在 UI 线程调用 `libObj.so` `Widget::{getLocalPos, setLocalPos}`（`0x005c8ff3` / `0x005c8fe5`），最多追踪 8 个实例；当实时波形图开启时将 `CH1`/`CH2` 移至 `(300.0f, 68.0f)`（渲染区 `x=304..538, y=92..135`），关闭或退出时在 UI 线程精确还原各实例原坐标。
4. **模式与交互**：支持 4 种模式——亮度波形（含 41% / 70% IRE 基准线与 H/L/P 统计）、RGB 分量示波器、波形 + 矢量示波器、11 档伪色（False Color）。单击切换模式，双击放大/还原；进入 MENU、`Fn`、白平衡（WB）、LUT 浮窗、DCAL 或相册回放时自动隐藏。

---

## 8. 电子快门自定义快门音效 (`a7r3_shutter_sfx.c`)

该模块历经多轮实机调优，最终实现了**不拖慢原生 UI、线程安全、支持 SD 卡任意长文件名 WAV 实时解码编码、并且几乎零延迟异步发声**的完整音频管线：

```text
快门触发 (ObjStillRecorder::ParseRecCntInfoPinCommand @ libObj+0x0120615c)
  │ 过滤 MWF::ObjMsg id=0x1003, sub_id=0x1003 (param 0x29)
  ▼
检查静音开关状态 (g_silent_shutter_on, 来自 Backup_read(0x01070b2c): 2=开, 1=关)
  │ 若为电子快门模式：trigger_seq++ -> futex_wake(&g_sfx_wake_seq)
  ▼
sfx_worker 独立工作线程 (kernel futex 零轮询休眠与微秒级唤醒)
  │ 已预加载/预注册至连续物理内存 (DmmCh + AvbbcPhycMem) 的 ADF 音频 (CUSTOM_KIND_ID=9)
  ▼
持久化 AdfCh(0x2b) -> DataflowInfraCh::sndAsyncDataflowMsg (libBizFw+0x00033a29)
  ├─ 包 1: setpath_msg (0x2004, cmd_id=0x0202, path=3 扬声器通路)
  └─ 包 2: sysreq_msg  (0x2004, cmd_id=0x0203, req=1 START, kind_id=9, loop=0)
  ▼
DSP / 音频服务异步播放 (< 1ms 投递返回，连拍不堵队列)
```

### 关键设计细节

1. **高灵敏度低侵入触发点**：钩住 `libObj.so` 中 `ObjStillRecorder::ParseRecCntInfoPinCommand` 虚表槽（VA `0x0120615c`），仅对 `g_msg_get_id(msg) == 0x1003` 且子参数 `0x29` 的子消息 `id == 0x1003` 计数并唤醒工作线程，耗时在百纳秒级。
2. **线程安全的静音拍摄判定**：在主循环或菜单打开时使用 `libObj.so` 导出的 `Backup_read(0x01070b2c)` 读取原厂持久参数，`2` 表示静音拍摄开（电子快门），`1` 表示关。**严禁在非主线程调用 `viewUnified2` 的 `CmnViewModelIfWrapper::getModelInfo`**（详见 [LESSONS_LEARNED.md](LESSONS_LEARNED.md)）。
3. **绕过 8.3 短文件名限制扫描 SD 卡**：A7R3 原厂高层 `Fsys_FindFirst` 会经 `fsys_CreatePathInfo` 拒绝超过 8.3 长度的目录名（如 11 个字符的 `SHUTTER_SFX`）。本模块通过 `Fsys_GetMountDrives()` 探测已挂载卡槽，调用 `fsys_GetDriveInfoFromPath()` 获取驱动器结构并加锁，直接调用底层 exFAT/FAT32 接口 `PrFILE_fsfirst` / `PrFILE_fsnext`（提供 `2112 B >= 0x828` 查找缓冲区）与 `pf2_fopen` / `pf2_fread` / `pf2_fclose`（或 TNTFS GOT 兜底），并在操作完成后立刻 `fsysDep_UnlockDevice()` 释放设备互斥锁。
4. **机内 WAV → Sony ADF 32 字节块编码器**：
   - 解析标准 RIFF/`fmt `/`data` 块（支持 8/16/24-bit PCM 以及 `WAVE_FORMAT_EXTENSIBLE 0xFFFE`）；
   - 双声道自动混缩为单声道，使用无除法器依赖的定点累加器（`u64_div_u32`）线性重采样至 `24000 Hz`；
   - 按每 31 个采样点打包成 1 个 32 字节的 Sony BFP 块（1 字节指数 `lo ∈ [0..8]` + 31 字节 `int8_t` 尾数，最长截断于 32 KB ≈ 0.68 s）；
---

## 9. 原生第 7 大类拓展菜单 (`a7r3_native_tab7.c` / Route A1)

与自绘 MD3 叠层不同，Route A1 直接将拓展功能融入索尼原厂 `ViewSettingMenu` + `PAS_MenuListTab` 管线，全程由原厂 GPU 与系统字库渲染，彻底避免全屏显存拷贝和 `ioctl` 重绘冲突：

1. **`CmnViewSettingNode` 树扩展 (`0x00a51c60`)**：在内存中构造精确的 40 字节 `cmn_setting_node` 节点树（1 个 Tab 根节点 `g_tab7_node` → 4 个 Page 节点 → 第 1 页 6 项、第 2 页 6 项、第 3 页 6 项（含 5 个原生二级菜单入口）、第 4 页 4 项（实时取景示波器 / 自动保存设置到卡 / 立即保存全部设置 / 恢复全部默认设置）；二级菜单为 `PAS_MenuListCategorizedItem`，其下的 SettingItem 与选项子节点同样在内存中构造），保持 `parent = NULL` 交由原厂 `CmnViewSettingNode::init()` 自动建立父子索引；复制 `root->children[0..5]` 到 `g_root_children7[0..5]` 并追加 `&g_tab7_node`，原子修改 `root->children` 与 `root->count = 7`。
2. **`PAS_MenuListTab` 预留第 7 槽排版、顶栏底框与图标校准 (`0x008bcb7c`)**：
   - A7R3 的 `PAS_MenuListTab` 为 `0..6` 分配了 7 份图标（`this+0x1840`）与前景叠层（`this+0x2720`）子控件，但 `.rodata` 坐标表第 `[6]` 项为全 0，且 7 大类时会将顶栏底框 `this+0x960` 切换到旧机型带 5 条错位竖线的 `0x0205cb44`。
   - 钩住 `PAS_MenuListTab` 虚表更新函数（`+0x1ac`），在原函数返回后调用 `place_wgt (0x0056d71b)` 与 `GEN_Icon::setImage (vtable +0x104)` 将顶栏底框重设为 `0x020cc146`；同时调用 `PAS_MenuListTab::getCurPageRowCount (0x0056d5c3)` 同步当前页有效行数给触摸模块。
   - **双层 105×66 资源适配 `91×66` 槽位**：底色 `0x0205d9b5/b7/b4` 与前景白图标 `0x0205cb79` 均来自旧系 `105×66` 资源表。通过对 `w_icon` 调用 `GEN_Icon::setScalingFlag(1)` + `setImageFilter(1)` 将背景无截断缩放入 `{ 533, 0, 91, 66 }`，再以 `ResourceManager::getImageSize (0x005c63e5)` 在运行时查出前景图真实像素宽高后按中心 `533 + (91 - w)/2` 放置 `w_bar`。
3. **`CmnViewProcessDataMgr` 纯内存状态托管 (`0x00a48b10`)**：复制原厂单例虚表并拦截 `getValue (+0x0c)`、`isGrayout (+0x24/+0x2c)`、`isDisable (+0x34/+0x38)`、`setValue (+0x44)`、`exec (+0x54)`。凡自定义 `proc_id ∈ [0x7f01..0x7f4b]`（`PROC_ID_EXT_MAX`，`0x7f20` 未分配）（含各二级菜单内的子项）均在 RAM 中路由到对应 SDK 开关或动态 SD 音效索引（其中 `0x7f07` 通过 `isDisableByVal` 实时隐藏超出 `a7r3_shutter_sfx_count()` 的空槽位），不触碰机身 `Backup` 存储。
4. **原厂字体 UTF-8 动态解析 (`TextSprite::SetString`)**：为新树节点分配合成资源 ID `0x7f010001..0x7f0100ff`，在 `TextSprite::SetString(res_id)` GOT 钩子中实时转向 `TextSprite::SetString(const char *utf8)`，直接使用原厂抗锯齿中文字体渲染标题、说明及 SD 卡 WAV 文件名。

---

## 10. 原生菜单纯内存触摸控制 (`a7r3_menu_touch.c`)

在第 7 大类第 1 页提供「菜单触摸控制」实时开关，开启后可在不修改任何 `.text` 指令、不扫描堆内存的前提下，直接触摸操作索尼原生菜单：

1. **非吞噬式触控释放监听 + OSAL 队列注入 (`a7r3_input.c`)**：
   - 在 `osal_rcv_msg_tmo` 的 `QID_TP_MAIN` 分支开启只读旁路监听（`g_tp_tap_watch`），依据 `w[2]` 按下/抬起状态（不硬编码过滤 `w[0]`）提取最新坐标并经 `InfraTp` 校准为 `0..639 × 0..479` 填入 `g_tap_ring`，**绝不吞噬触控消息**，保证实时取景触摸对焦与相册触控完全原生工作。
   - 通过 `osal_valloc` + `osal_snd_msg` 向 `QID_INPUT_MAIN` 注入按下/释放键码（`UP=0x003`、`DOWN=0x030`、`LEFT=0x015`、`RIGHT=0x1af`、`ENTER=0x1ac`、`MENU=0x1ab`、`FN=0x7095`）。
2. **RW 虚表对象生命周期追踪（零堆扫描）**：
   - 挂钩 `viewUnified2.so` 中的 `ViewSettingMenu`（`~D1Ev/+0x20`、`~D0Ev/+0x24`、`onEvent/+0xec`）、`PAS_MenuListCategorizedItem`（`+0x1ac`）、`PAS_MenuListGroupedItem`（`+0x1ac`）以及 `viewUnified7.so` 中的 `ViewWhiteBalance`（`~D1Ev/+0x20`、`~D0Ev/+0x24`、`onEvent/+0xec`，支持懒加载补挂），销毁时自动清空悬空指针。
   - 在索尼 UI 线程内部缓存当前页有效行数（`PAS_MenuListTab::getCurPageRowCount`）与弹窗真实选项总数（`0x0053be95`），避免跨线程调 C++ 虚接口。
3. **零 `.text` 补丁一步直达导航**：
   - 挂钩 `PAS_MenuListTab` 虚表 `+0x1b0`（行步进目标计算）/ `+0x1b4`（大类切换目标计算），以及自定义按键页 `+0x1b0`，在收到单次 `UP` 或 `Fn` 按键时按原厂返回值结构覆写目标分类/目标行，实现 7 大类与 6 行菜单一步高亮直达。
4. **基于 `640×480` 实机截图校准的命中区与防穿透机制**：

| 画面层级 / 状态 | `640×480` 校准坐标 | 触发动作 |
| --- | --- | --- |
| 不可设定提示 (`caution & 0x4000`) | 全屏 `0..639 × 0..479` | 发送 `ENTER` 关闭提示保留菜单 |
| 二级弹窗 (`state=1, level=2, open=1`) | 外框 `[49, 21, 592, 456]`；选项 `x=97..544, y=91..396` (`51px/行`) | 框外发 `MENU` 取消；有效行结合 `top` 偏移步进至 `target` 后发 `ENTER`；留白忽略 |
| 顶栏 7 大类 (`state=1, level=1`) | `y=0..64`；`[17,104]..[535,624]` 共 7 槽 | 置 `g_req_mlt_cat` + 发一次 `FN` 一步切换 |
| 标题栏翻页 (`state=1, level=1` 或 `state=5`) | `y=65..124`；左 `x=12..220`，右 `x=420..635` | 发送 `LEFT` / `RIGHT` |
| 主菜单 / 按键列表 6 行 | `x=17..622, y=125..429`（均分 6 行） | 受实际行数限制；一步直达高亮 + 发 `ENTER` |
| 功能分配页 (`state=6`) | `y=125..429`；左列 `<87`，中区 `87..553`，右列 `>=554` | 左右整列 `LEFT`/`RIGHT` 翻页；中间一步选行 + `ENTER` |
| 白平衡专用页 (`ViewWhiteBalance`) | 左侧滚轮 `x=0..113, y=51..385`（5 槽 × `67px`） | 中央槽发 `ENTER`；上下 1～2 槽发 `UP`/`DOWN` 步进 |

> 同时内置 350 ms 同点抖动过滤，并在每次动作执行完成后立即清空 `g_tap_ring`，防止单次点击穿透进入新打开的子页面或弹窗。


---

## 11. 自定义 LUT 管线与 SD 卡内核模块自加载 (`a7r3_lut.c` / `a7r3_kmod.c` / `src/kmod/`)

1. **内核侧 `a7r3_fl4.ko`**：freestanding 构建（`tools/build_lut_kmod.py`），纯 RAM 加载，不写 Flash。接管 BIONZ X 4 条图像管线的色彩矩阵 / 系数 / 3D 网格 / Gamma，采用**双 Bank Ping-Pong ABI v2**（`src/kmod/a7r3_fl4_abi.h`）切换参数，运行期生效，断电即恢复。同一模块还承载 B 门 14-bit RAW、原生 4:3 画幅与视频/H.265 编码参数控制。`a7r3_fl4` 为 `[permanent]` 模块（避免 `rmmod` 时图像线程滞留跳板），菜单切回「关闭」即可直通原厂，彻底清除需完全断电冷启动。
2. **只读探针 `a7r3_lut_probe.ko`**：`a7r3_kmod_ensure_fl4()` 先加载探针并读取内核日志，必须出现 `verified X/X sites`（`X >= 6` 且无 `MISMATCH` / 不可读行）才继续卸载探针并加载 `a7r3_fl4.ko`；任一检查失败即 **Fail-Closed**（LUT 页置灰）。模块镜像从 SD 卡 `A7R3EXT\LUT_PRB.KO` / `A7R3EXT\FL4.KO` 读入 RAM 后经 `init_module` / `delete_module` 系统调用装载，不落地 `/tmp_bt` 或 Flash。该路径同时是固化入口 SD 自加载的核心。
3. **用户态 `a7r3_lut.c`**：解析 `ZPLOOK01`（`.zplook`，最多 64 组）与 `ZVLOOK01`（`.bin`）风格包，最多 16 个包，内置 `prebuilt/default-18.bin`；SD 卡 `/LUT/`、`/ZVC/` 目录通过底层 `libInfraFsys` 接口扫描（FAT32 / exFAT）。参数 `强度`（`10%~200%`）、`对比度`、`饱和度`、`高光`、`阴影`、`褪色` 在用户态合成后写入 `a7r3_fl4` 的备用 Bank 并原子翻转；检测到 S-Log / HLG 等非标准 Gamma 轴时自动旁路。

## 12. 1/4 屏实时浮窗 (`a7r3_lut_view.c` + `a7r3_fb_panel_*`)

- **不透明侧边栏**：`168×416`（`y = 32..448`）的 RGBA4444 离屏舞台，由 `a7r3_fb_panel_set/hide/is_active`（`src/core/a7r3_fb.{h,c}`，最大 `176×424`）合成到 `flipA` / `flipB` / `render` 三块显存，保持实时取景 75% 区域不被遮挡；不依赖原生 `@V020` 叠层，也无需透明混合。
- **绘制**：`a7r3_draw_*_s`（`src/core/a7r3_draw.{h,c}`）为带 stride 的绘制原语，字模由 `tools/gen_lut_view_font.py` 预渲染为 4-bit CJK 掩码头文件 `a7r3_lut_view_font.h`。
- **触发与输入**：取景页长按 `Fn / MENU / C1 / C2 / C3 / C4`（`A7R3_KEY_C1..C4`，`a7r3_input_set_panel_cb`）唤出；浮窗打开期间由 `a7r3_input.c` 在 `osal_rcv_msg_tmo` 分流方向键（上下选项、左右调值），支持左右停靠与「半按快门退出」开关。
- **菜单内唤出**：二级菜单「打开实时 LUT 浮窗」通过 `a7r3_menu_touch.c` 的退出状态机 `a7r3_menu_exit_begin/cancel/step` 轮询菜单关闭并稳定 200ms 后弹出浮窗（该路径实机仍有异常，见 [TODO.md](TODO.md) 已知问题）。
- **八向圆形快捷菜单**（`a7r3_radial_menu.c/.h`，字模 `a7r3_radial_menu_font.h` 由 `tools/gen_radial_menu_font.py` 生成）：复用与 LUT/屏幕校色相同的 `a7r3_fb_panel_*` 稳定面板（176×176，屏幕中央 x=232,y=152，保存/恢复底层像素，每次 present 后重绘），不使用实时示波器的 fast overlay 路径。长按 `radial.shortcut`（0=关/1=Fn/2=MENU/3..6=C1..C4，0.45s）后显示无高亮的八扇区圆盘；摇杆方向为独立 code `0x70f7`，其 status 是方向位掩码（硬件位：上=1、下=2、左=4、右=8；代码内转换成上/右/下/左后查 8 向扇区），相邻位同时按下 = 对角高亮，status=0 = 松开清零；波轮/转盘事件首次高亮上方，之后按方向顺时针/逆时针循环；松开长按键时执行高亮扇区：上=LUT 浮窗、右=屏幕校色、下=包围对焦浮窗、左=实时取景示波器（切换其当前模式的开关），其余四斜向留空。新增独立输入槽 `a7r3_input_set_radial_key_cb` / `a7r3_input_set_radial_raw_cb`；与 LUT、屏幕校色、包围、EV 长按波轮四者快捷键互斥（共 5 路）。实时波形图仍用 overlay 主槽（会盖在 panel 上方），圆盘打开期间 `a7r3_lv_wave_tick` 调用 `lv_hide()` 隐藏波形，关闭后自动恢复。

## 13. 机背屏幕校色 (`a7r3_display_cal.c`)

- 写入 CXD90045 **VPH 输出端 3×3 CCM** MMIO（机背 LCD 与 OLED EVF 共用），**仅作用于机背屏**：通过读取 RTOS RAM 中当前活动显示设备编号，`dev >= 3`（EVF）一律跳过。
- **7 轴手动调节**：`色温 / 色调 / 饱和度 / 色相 / R / G / B` 各 `-10..+10`，在用户态合成为 Q2.9 定点 CCM；另有 6 档预设（原厂 / 去绿 / 暖 / 冷 / 鲜艳 / 手动自定义）。
- **实时浮窗与对比**：复用 `a7r3_fb_panel_*` 的 1/4 屏侧边栏，`Fn` 一键对比原厂（恢复单位矩阵），字模来自 `tools/gen_dcal_font.py`。
- **SD 持久化**：`a7r3_shutter_sfx_write_sd_file` 在 `/dev/mmc` 守卫下写入统一配置 `A7R3EXT\CONFIG.CFG`（FAT32 `pf2_*` / exFAT `mcmn_drv_tntfs_*`，由 `a7r3_config.c` 管理），启动时自动读取；找不到时回退读取旧版 `A7R3EXT\DCAL.CFG` 迁移。仅写 SD 卡，不写机内 Flash。

## 14. 包围对焦 (`a7r3_focus_bracket.c` / `a7r3_focus_bracket_view.c`)

在取景页由快门触发，按设定的张数（`3~99`）、步幅（`1~10` 步）与方向自动切入 MF 并经 `viewUnified2.so` 的 `CmnViewModelWrpCameraWPHFocusDrive` 对焦驱动步进、连拍，可选「拍完回原点」与「照片以组显示」（钩 `libObj.so` / `libmpr.so` 连拍组接口）；偏移均为 v3.10 `viewUnified2.so` Thumb-2 / `libObj.so` GOT 已验证地址。包围对焦序列开始时通过已钩住的 `CmnViewProcessDataMgr` 原生设置读写（`a7r3_native_tab7_get_native_value/set_native_value`）读取「自动检视」当前值（proc_id `0x44`），临时设为 `3`（关），序列清理时恢复原值。`CmnViewModelWrpStlRecAutoReview::stopAutoReview()`（`0x002d0409`）实测调用 118 次对自动检视预览无效，已弃用。所有原生 set 写入以 `SDK_NATIVE_SET=proc:val` 记入日志。

- **侧栏浮窗**（`a7r3_focus_bracket_view.c/.h`，字模 `a7r3_focus_bracket_font.h` 由 `tools/gen_fb_view_font.py` 生成）：与 LUT/屏幕校色共用 `a7r3_fb_panel_*` 的 168×260 不透明左侧栏（同一时间只允许一个浮窗），只保留 4 行：开始/停止、张数、步幅、方向。菜单项「打开包围对焦浮窗」先走 `a7r3_menu_exit_step` 退出原生菜单再绘制；新增独立输入槽 `a7r3_input_set_fbview_cb`，`fb.shortcut`（0=关 / 1=Fn / 2=MENU / 3..6=C1..C4）长按 0.45s 为**开/关切换**：浮窗（侧栏或计数小窗）未显示时长按打开完整侧栏，已显示时再长按则关闭；拍摄中用户长按关闭后本轮不再自动弹出（下一次新序列开始时恢复自动计数）。快捷键与 LUT、屏幕校色、EV 长按波轮四者互斥。
- **拍摄中收缩计数**：序列运行（`a7r3_focus_bracket_is_running()`）后浮窗自动缩成 112×52 的 `已完成/总张数` 小窗，数据来自 `a7r3_focus_bracket_get_done_count()/get_total_count()`。`fb.hud`（菜单「拍摄时状态常驻」，默认开）开启时即使从原生菜单启动序列也会自动显示计数窗，并在结束后保留最终计数；关闭时恢复原有短 toast 提示逻辑。`a7r3_focus_bracket_reset()` 同时复位 `fb.hud`。
- **配置键**：`fb.hud`、`fb.shortcut` 新增在 `a7r3_config.c`，随统一 `A7R3EXT\CONFIG.CFG` 持久化；原生二级菜单「包围对焦设置」由 1 页扩为 2 页（第 2 页：拍摄时状态常驻 / 浮窗快捷键 / 打开包围对焦浮窗，PROC ID `0x7f4c..0x7f4e`）。
- **围绕焦点模式**（`fb.dir = 2`，菜单「围绕焦点」）：以当前对焦点为中心，先向近端移动 `N/2` 个步进到最近端起点，再按近→远拍摄奇数 `N` 张（中心位于正中一张）；`拍完回原点` 在围绕模式下回到中心焦点。取景按快门只作为触发：等待期间 `a7r3_long_exp_set_s2_on_block(1)` 让 `a7r3_fl4.ko` 的长曝补丁临时屏蔽 RTOS 的 `S2_ON` 处理（同时 `fb_key_intercept_cb` 在 `g_fb_center_arm` 时吞掉 S2 全按输入事件），触发后立即恢复，因此物理全按不会在中心产生照片；随后自动移到起点再拍，每组最后恢复长曝模块的常规 S2 阻断状态。近、远→近两种模式触发方式不变。张数选项统一为 `5~21` 的奇数（`5/7/9/11/13/15/17/19/21`），步进保持原有 10 档不变。

## 15. 视频增强与实验性 H.265 (`a7r3_video_mod.c` / `a7r3_hevc_mux.c`)

- `a7r3_video_mod.c`：钩 `CautionConfig.so` 与「记录设置」菜单，追加 `150M / 200M / 250M` 码率档、`1080p` 超采（全幅 4K / S35 5.2K）与短 / 超短 GOP；`a7r3_fl4.ko` 在内核侧改写编码器配置。
- `a7r3_hevc_mux.c`：钩 `libmpr.so` `M4MainRec` / `M4Rec` 的 MP4 封装，仅在内核报告当前编码配置已转为 HEVC 时把 codec 属性切为 `hvc1` / `hvcC`，其余时间原样透传。
- **已知限制**：H.265 录制片段目前**机内无法回放**（见 [TODO.md](TODO.md)）；`src/kmod/a7r3_hevc_probe.c` / `a7r3_hevc_pb_probe.c` 与 `src/entries/probe_hevc_*.c` 为调查回放路径的实验探针，不参与默认构建。

## 16. UI 60fps 加速 (`a7r3_perf_fix.c`)

仅用 GOT 原子替换（`libObj.so` / `viewUnified2.so` 已验证槽位）解除菜单 30fps 帧步长锁定，并缩短过场动画帧数与按键连发延迟；关闭开关或 `quit` 时还原。

## 17. 5GHz Wi-Fi、B 门 14-bit RAW 与原生 4:3

- `a7r3_wifi5g.c`：在 `libbackup.so` 的 NVRAM / 频段 / 信道 `Backup` 查询 GOT 与 `libNetService.so` `NsP2PStartGroupOwner` 频段点位处虚拟化 Backup ID（纯 RAM，零 Flash 写入），提供 `关闭 / 自动 / 信道 36 / 44 / 149 / 161`。
- `a7r3_bulb14.c`：通过 `a7r3_fl4.ko` 解锁 B 门 14-bit RAW，开启长曝降噪时自动回落 12-bit。
- `a7r3_aspect43.c`：通过 `a7r3_fl4.ko` 与 `viewUnified2.so` `StillImageSize` 元素虚表挂接原生 4:3 画幅及 JPEG 尺寸。

## 18. 固化入口与 SD 卡部署 (`tools/export_sd_pack.py`)

`export_sd_pack.py --clean` 生成可直接拷贝到卡根目录的 `sd_card/`（已 gitignore）：`A7R3EXT/PLUGIN.SO`、`A7R3EXT/FL4.KO`、`A7R3EXT/LUT_PRB.KO`、`A7R3EXT/DUALHUD.BIN`、`A7R3EXT/DUALHUD2.BIN`、`A7R3EXT/README.txt`、`LUT/default-18.bin`。固化入口由用户**开机后手动触发注入**，不会开机自动执行，因此无开机死循环风险。同一 `demo_native_tab7_ram.so` 同时支持 USB 注入与 SD 自加载（成功时弹出 `"EXT LOADED"` 提示）。

## 19. 主循环与初始化顺序 (`src/entries/demo_native_tab7.c`)

`demo_native_tab7_ram.so` 构造函数拉起 `native_tab7_worker`，安装顺序：`fb ioctl + VDF 钩子 → input → pb_focus → pb_wave → lv_wave → audio_pos → disp_state → ai_bridge（实验性）→ shutter_sfx → dual_hud（独占 getResID 并转发 disp_state_on_res）→ menu_touch → gesture → frame_mask → kmod_ensure_fl4（必须在 shutter_sfx 之后、lut 之前）→ lut → bulb14 → aspect43 → staple_track → wifi5g → focus_bracket → video_mod → display_cal → perf_fix → rear_lcd60 → lut_view → focus_bracket_view → long_exp → ev_dial → radial_menu → native_tab7`（成功后 `config_load_and_apply`）。主循环按周期调用各模块 `tick`（`display_cal` + `config` 每 150 ms、`pb_wave` 每 100 ms，其余每轮：`gesture` / `menu_touch` / `pb_focus` / `lv_wave` / `radial_menu` / `frame_mask` / `lut_view` / `display_cal_view` / `focus_bracket_view` / `long_exp` / `ev_dial`），并同步 `audio_pos_set_moved(lv_wave != OFF)`。卸载按相反顺序还原全部 GOT / `vptr` / COW 页与显存。