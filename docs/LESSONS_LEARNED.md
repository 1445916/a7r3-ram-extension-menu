# 实机调试踩坑记录与根因分析 (Lessons Learned)

本文档完整记录在 Sony ILCE-7RM3 (v3.10) 真机纯 RAM 调试过程中遇到的所有隐蔽陷阱、现象定位过程及最终验证的解决方案，避免后续开发重蹈覆辙。

---

## 1. 显存与界面绘制篇

### 1.1 不带 `O_SYNC` 映射 `/dev/mem` 导致缺块与雪花
- **现象**：直接向映射出的物理显存写像素后，屏幕出现横向断裂、花屏或刷新滞后。
- **根因**：ARM CPU 的 L1/L2 Cache 会缓存普通 `mmap(/dev/mem)` 的写操作，显存控制器绕过 CPU Cache 直接扫描物理 RAM。
- **解决**：必须以 **`O_RDWR | O_SYNC` (`0x101002`)** 打开 `/dev/mem`，且每次批量写完执行 `dsb` 指令。

### 1.2 `render` (`0x202E0200`) 与 `flipA/B` 排列完全不同
- **现象**：按线性行优先写入 `0x202E0200` 画面严重错位成马赛克且上下颠倒。
- **根因**：`0x202E0200` 是 GPU 渲染目标，采用 **8×8 Morton Z-order 分块 + 垂直上下翻转 (`yy = 479 - y`)**；而 `0x23A80000`/`0x23B16000` 为常规线性行优先。
- **解决**：实现 `a7r3_morton_index(x, y)` 预打包函数，一次性生成线性与 Morton 两份缓存后再突发拷贝。

### 1.3 原生图标穿透与闪烁
- **现象**：打开拓展菜单后，几百毫秒内屏幕上原厂电池/图标或半透明灰条又闪回覆盖自定义菜单。
- **根因**：只检测第 0/1 列的简单采样会漏掉窄横条；同时 `im.elf` 内部在 GPU `ioctl` 前后仍会局部提交绘制。
- **解决**：改为 60 条带 **互质步长抽检 (`BAND_STEP = 79`, 与行宽 320 互质)** + 每 5 ms 轮询 2 个全带全量比对 + 原子挂钩 `libObj.so` `ioctl` GOT (`0x0121cad0`) 在每次提交前后立即自愈。

---

## 2. 链接器与纯 RAM 注入篇

### 2.1 `DT_RELCOUNT` 导致 glibc 2.11.2 `ld.so` 当场崩溃
- **现象**：使用新版 `ld.lld` 默认参数链接出的 `.so` 在机内 `dlopen(..., RTLD_NOW)` 时立即触发段错误/崩溃。
- **根因**：`ld.lld` 默认启用 `-z combreloc` 输出 `DT_RELCOUNT`，与旧版 glibc 2.11.2 `ld.so` 的 `BIND_NOW` 重定位路径不兼容。
- **解决**：链接必须强制传入 **`-Wl,-z,nocombreloc`**，并在 `build_addon.py` 中将其列为硬性编译检查项。

### 2.2 `libObj.so` 数据段与文件偏移存在 `+0x8000` 差值
- **现象**：根据静态文件偏移计算出的 `ObjStillRecorder::ParseRecCntInfoPinCommand` 虚表槽位指向错误地址，挂钩无触发甚至破坏邻近数据。
- **根因**：`libObj.so` 的 `PT_LOAD[1]`（RW 段，包含虚表与 GOT）在运行时的虚拟地址相较文件偏移存在 **`+0x8000`** 对齐间隙（文件偏移 `0x011fe15c` 实际位于 `libObj + 0x0120615c`）。
- **解决**：所有 RW 槽位必须按 `PT_LOAD` 的 `p_vaddr`（如 `0x0120615c`）而非裸文件偏移计算。

### 2.3 `DL_RC_25` 报错与禁用 `dlclose()`
- **现象**：当进程中仍有被挂钩的线程存在，若贸然反复重试或执行 `dlclose()` 会导致 `DL_RC_25` 或直接死锁崩溃。
- **解决**：严禁 `dlclose()`；热更新时先安全 `addon_quit` 还原全部 GOT/vptr 并确认工作线程退出，再以单调递增新文件名 `/tmp_bt/addon_ram_N.so` 加载。

---

## 3.1 相册信息页波形图篇

- **GPU 半透明混合会污染叠加层**：原生 UI 用 GPU 混合画半透明层，会改写我们叠加层的像素，之后再清就清不干净（表现为连拍组封面残影、"溶解"）。叠加层必须在原生开始绘制前**同步**撤掉，且隐藏时只清除仍等于我们像素的点。
- **回放缓冲是 3 个 4 MB 的环，基址低 12 位随画幅变**：写死 `0x3a800000` 会在翻一页后失效；用 VPH 块基址 `& ~0xfff` 并限定在映射范围内。
- **别用画面内容猜照片宽度**：缓冲里未用的列可能是噪点、横纹、上一张的残图或纯黑，全黑的天空和竖拍黑边无法区分（月亮照片曾被裁成月亮周围一小条）。用回放回调里的 `main_w/main_h/rot` 直接算。
- **抓缓冲要小块**：一次 `dd` 约 4 MB 的 `/dev/mem` 并 base64 回传时串口超时、相机随后从 USB 上消失（推测与大块读取有关，未确认根因）；之后每次不超过约 340 页（约 1.3 MB）即稳定。MMIO 只能用 mmap2，不要 `dd`/`read`。
- **不要 `ioremap` `0x80000000` 及以上物理地址**，会让相机重启。

## 3. 相册对焦点功能篇

### 3.1 连拍组内/组外、DISP 直方图与 MENU 冲突
- **现象**：浏览连拍分组封面时残存上一张照片的红框；按 DISP 切到直方图或按 MENU 键时红框仍漂浮在菜单上；缩放回缩略图界面红框不消失。
- **解决**：结合 `ViewSinglePb` 生命周期钩子、`GetDispType` GOT（`0x008cc9d4`）、`VU2_GROUP_PB_STAT_OFF` / `VU2_CONT_PB_GRP_OFF`、以及 `a7r3_input` 中的 MENU 键活动序列号实时控制显隐与复原。

---

## 4. 电子快门自定义音效篇（重点排查实录）

### 4.1 静音拍摄参数枚举反直觉
- **现象**：按常规逻辑以为 `1 = ON, 0 = OFF` 导致在电子快门模式下始终判定为机械快门而跳过发声。
- **实机验证**：`param 0x293` / Backup ID `0x01070b2c` 实际采用 **`2 = ON（静音拍摄开），1 = OFF（静音拍摄关）`**。

### 4.2 `AdfCh::SysSetPath(1)` 导致“调用成功但无声”
- **现象**：音频测试试听无报错且返回成功，但机身扬声器毫无声音；并且 `SysRequest` 的参数顺序和固件预期不符。
- **根因**：`libObj.so` 内部音频通路查表值为 `{3, 0, 2}`，**`path = 3` 才是有效的机身扬声器通路**，而 `path = 1` 代表静音/空闲态！同时 `SysRequest` 正确参数序为 `(self, req=1, reserve=0, kind_id, loop=0)`。

### 4.3 SD 卡 `/SHUTTER_SFX/*.wav` 无法识别 (`SDK_SFX_SD_CNT=0`)
- **现象**：`Fsys_FindFirst` / `Fsys_Open` 始终返回失败。
- **根因**：
  1. `libInfraFsys.so` 高层接口内部会调用 `fsys_CreatePathInfo`（`0x1cff8`），该函数严格限制 **8.3 短文件名**；`SHUTTER_SFX` 共 11 个字符被直接以 `0x80000041` 拒绝。
  2. 原型阶段预留的 `findInfo` 缓冲区仅 `2080` 字节，但实机反汇编显示 `sizeof(findInfo) == 0x828`（`2088` 字节），过小导致越界/失败。
- **解决**：绕过 `fsys_CreatePathInfo`，通过 `fsys_GetDriveInfoFromPath` 锁定设备后直接调用底层 `PrFILE_fsfirst` / `PrFILE_fsnext`（缓冲区扩大至 **`2112 B`**）及 `pf2_fopen` / `pf2_fread` / `pf2_fclose`（或 TNTFS GOT），并及时调用 `fsysDep_UnlockDevice()` 解锁。

### 4.4 用户 `.wav` 文件实际为 MP3 封装 (`SDK_SFX_WAV_HDR=0x550100bb`)
- **现象**：SD 卡文件能扫出来，但加载时被 WAV 解析器拒绝，日志打印 `audio_fmt = 0x55`。
- **根因**：部分网上下载的 `.wav` 音效文件实为 RIFF 容器内封装的 MPEG Layer-3（`0x0055`），并非未压缩 PCM。
- **解决**：扩展机内解析器支持 8/16/24-bit PCM 以及 `WAVE_FORMAT_EXTENSIBLE (0xFFFE)`，并在文档明确引导用户用 `ffmpeg` 转为 `pcm_s16le` 24 kHz 单声道 WAV。

### 4.5 原生 UI 严重卡死（按 MENU 1s+、连拍缓存条/写卡灯/EVF/相册全部迟滞）
- **现象**：开启模块后，相机除了能正常对焦拍摄外，整个原厂 UI 极其卡顿：MENU 响应延迟超过 1 秒，连拍缓存进度条卡死，写卡指示灯不亮，遮挡 EVF 不切换，相册难以打开。
- **根因分析**：`a7r3_shutter_sfx.c` 此前为了实时读取静音状态，在后台工作线程调用了 `viewUnified2.so` 的 `CmnViewModelIfWrapper::getModelInfo`（`0x2ce4fe -> 0x38ccf8`）。该函数内部会读写属于 **`Appframework` 主线程 (`tid=392`) 独享的非线程安全 `CmnMRUtil` `std::map` 容器**，跨线程并发访问直接破坏了其内部状态/锁结构，导致 `Appframework` UI 调度线程几乎停止工作。
- **根治方法**：**彻底移除 `a7r3_shutter_sfx.c` 对 `viewUnified2.so` 的任何调用**，改由 `libObj.so` 导出的线程安全持久化读取接口 `Backup_read(0x01070b2c)` 直接查询静音拍摄状态。实测日志稳定输出 `SDK_SFX_ESHUT_VAL=0x2`、`SDK_SFX_ESHUT=0x1`，原生 UI 恢复原厂流畅度。

### 4.6 电子快门发声延迟 ~200 ms 与连拍拥堵
- **现象**：最初版本工作线程采用 5 ms 轮询睡眠，且每次触发先后同步调用 `AdfCh::SysSetPath` 和 `AdfCh::SysRequest`，连拍时声画明显脱节。
- **实测打点 (`SDK_SFX_TIMING=`)**：`AdfCh::SysSetPath` 单次耗时可达 `37~91 ms`，而同步 `AdfCh::SysRequest` 高达 **`186~205 ms`**。
- **解决**：
  1. 用 ARM Linux **`futex` (`SYS_FUTEX=240`)** 替代 5 ms 轮询，实现从快门回调到音频线程唤醒的零空转、微秒级响应；
  2. 在 `sfx_worker` 中持久维护一个 `AdfCh(0x2b)` 实例，消除反复构造/析构 IPC 通道开销；
  3. 改用底层 **`DataflowInfraCh::sndAsyncDataflowMsg` (`libBizFw + 0x00033a29`)** 异步“发后即忘”方式向 `ADF_DEST_ID (0x0058003f)` 投递 `0x0202`/`0x0203` 消息，投递延迟降至 `< 1 ms`，彻底解决连拍快门声拥堵。

---

## 5. 原生第 7 大类与菜单触摸开发篇

### 5.1 顶栏出现 ~5 条细竖线、且第 7 大类只有背景色没有图标
- **现象**：首次将 `CmnViewSettingNode` 根数量从 6 扩展到 7 时，顶栏横条下多出约 5 条错位竖线，第 7 个大类有彩色背景却没有前景图标。
- **根因**：
  1. `PAS_MenuListTab` 会按 `tabCount` 查 `.rodata` 表（`0x77c2f0`）调用 `GEN_Icon::setImage(this+0x960, table[tabCount], 0)`：`tabCount=6` 用 A7R3 原生 `0x020cc146`，`tabCount=7` 会落回旧款带 5 条错位分隔线的 `0x0205cb44`。
  2. 旧系资源 `0x0205d9b5/b7/b4` 是**双层结构**中的纯底色瓦片，前景白色图标由 `key=0x02` (`this+0x1a60`) 单独叠绘，此前将 `key=0x02` 设成透明空白图 `0x0205c6bd` 导致无图标。
- **解决**：更新后主动将 `this+0x960` 设回 `0x020cc146`，并将 `key=0x02` 设为 Sony 同套前景白图标 `0x0205cb79`。

### 5.2 第 7 大类右侧边缘截断且图标未在背景居中
- **现象**：贴出图标后，右侧边缘呈截断感，白色前景图标相对底框偏移。
- **根因**：真机调用 `ResourceManager::getImageSize (0x005c63e5)` 实测 `0x0205d9b5` 与 `0x0205cb79` 均为 **`105×66` (`0x690042`)**，而 A7R3 顶栏单槽位为 **`91×66` (`0x5b0042`)**；且 `GEN_Icon` 默认 `scalingFlag = 0`，直接按 `105×66` 原寸绘制到 `x = 638` 溢出槽位。
- **解决**：对底图 `w_icon` 调用 `GEN_Icon::setScalingFlag(1)` + `setImageFilter(1)` 缩放入 `{ 533, 0, 91, 66 }`，前景 `w_bar` 保持原比例按 `x = 533 + (91 - w)/2` 居中对齐。

### 5.3 `QID_TP_MAIN` 触摸监听误过滤 `w[0]` 导致无响应
- **现象**：开启菜单触摸开关（`SDK_MTOUCH_EN=0x1`）后，`SDK_MTOUCH_TAP=` 从未触发。
- **根因**：`nm_osal_rcv_hook` 错误追加了 `w[0] == 0x06000001u` 过滤；移除 `w[0]` 硬编码并按 `w[2]` 按下/抬起状态捕获后即正常入队。

### 5.4 `ViewSettingMenu` 析构挂钩需同时拦截 `+0x20 (~D1Ev)` 与 `+0x24 (~D0Ev)`
- **现象**：若仅挂钩 `~D1Ev`，当系统以 `deleting destructor (~D0Ev)` 销毁菜单时，`~D0Ev` 内部直接 `bl` 静态跳转到 `~D1Ev` 而不经过虚表，导致遗漏清空野指针。
- **解决**：同时挂钩虚表 `+0x20` 与 `+0x24` 两个析构槽位。

### 5.5 零 `.text` 补丁实现一步直达行/大类切换
- **方案对比**：早期外挂扫描方案需要临时写进程代码页（`0x56e372` / `0x56e312` 等 2 字节 Thumb 指令）实现一步跳转；而在进程内 RAM 方案中，直接挂钩 `PAS_MenuListTab` 虚表 `+0x1b0`/`+0x1b4`（以及自定义按键页 `+0x1b0`）即可在原函数返回结构中合法覆写目标分类与目标行，实现 **0 字节 `.text` 修改 + 0 堆扫描**。

---

## 6. H.265 (HEVC) 4K 录制篇

### 6.1 编码侧与封装侧必须原子同步，否则录出坏文件
- **现象**：RTOS 已把编码器切到 HEVC，但 MP4 仍按 AVC 写属性（或反过来），文件在电脑与机内都无法播放。
- **根因**：编码通路在 `av-cam.bin`（`set_config_param`），封装通路在 `libmpr.so`（`SetRecAttribute`），两者分属内核态与用户态，没有天然的先后保证。
- **解决**：`a7r3_video_mod.c` 先 `a7r3_hevc_mux_install()` 再下发 `A7R3_VID_FLAG_HEVC`；装钩子失败立刻把选项回落 H.264，同一次下发即按 H.264 生效。内核用 `a7r3_hevc_active` 记录本次是否真的转换成功，用户态经 `A7R3_VID_CMD_HEVC_STATE` 查询，只有为 1 才改 `attr[2]`。关闭总开关 / `reset` / 卸载都先卸封装钩子再 unhook 内核。

### 6.2 新增模块要同时补齐「构建列表 + 头文件定义 + 菜单接线」三处
- **现象**：`a7r3_hevc_mux.c` 已写好却从未参与编译；`a7r3_native_tab7.c` 引用了 `A7R3_VID_CODEC_OPT_COUNT`、`a7r3_video_mod_get_codec/set_codec`，但头文件里没有定义；新字符串 `case` 少了结尾分号。
- **根因**：上一次会话在接线途中被配额中断（429），落盘状态是「半整合」，只读代码看不出缺口，必须靠 `-Werror` 全量编译暴露。
- **解决**：恢复中断任务时先按磁盘实际状态编译一次，再按报错补齐：`tools/build_addon.py` 的 `MODULE_SRCS` 加入新模块、头文件补宏与函数声明、源文件补实现与生命周期。另注意脚本批量替换中文字符串时不要写出 `\uXXXX` 转义（C 里不是中文），也不要吞掉行尾分号。

### 6.3 机内回放 HEVC「无法显示」——未解决
- **现象**：整合前的探针路线录出的 H.265 60M `hvc1` MP4 在电脑播放正常，机内相册提示「无法显示」；播放 proxy 曾黑屏卡死。
- **已排除/已知**：录制、对焦、写卡、文件封装均正常；回放期 `dec_start` 参数里没有宽高，分辨率来自码流本身。
- **待查方向**：怀疑 VPS/SPS/PPS 未从 `hvcC` 正确取到并送给解码器。尚未抓到 RTOS 侧报错，未定位。菜单说明字符串已如实标注「机内回放暂不支持，请在电脑播放」。

---

## 7. VDF 同步、音量条位移与双显 V2 实机踩坑篇

### 7.1 `ioctl` 竞态闪烁 vs `SetEntry_OsdImageSizeInfo` 1:1 同步
- **现象**：仅靠 `ioctl (0xc0048211/2)` 在实时取景下绘制波形图/伪色时，会出现随机像素块消失或被原厂 UI 遮盖。
- **解决**：挂钩 `libObj.so` `C_DataflowInfra_StdData_OSD::SetEntry_OsdImageSizeInfo`（`0x0121a504`）在 VDF 扫出 `PA0` 前 1:1 合成，仅在视频模式该接口 >150 ms 未活跃时回退 `ioctl 0xc0048211`。

### 7.2 抓屏 `0x202E0200` 偏紫/偏粉
- **根因**：离线解码脚本误把 `alpha` 放在 `[15:12]`（与实际 `RGBA4444` 相反）。
- **解决**：按 `r=[15:12], g=[11:8], b=[7:4], a=[3:0]`（8×8 Morton Z-order，底行优先）解码即可还原真实色彩。

### 7.3 直接改写 `master_camera.uxc` 槽表会导致切 `DISP` 重启
- **现象**：`probe_mc_merge*.so` 试图扩写 `master_camera.uxc` 尾部槽表合并 `0x26`/`0x29`/`0x2a`，切 `DISP` 即重启。
- **解决**：废弃槽表改写，沿用 `a7r3_dual_hud.c` 已验证的 `.bss` 内联 `RecordPtr`（`tag=0`）+ `~RecordPtr` 还原方案；同时在 `switchLcdDisp`（`0x001b1f24`）将 `mode 4` 映射为 `1`，让原厂原生创建 `LayoutST_NORMAL_WITH_INFO_LR` C++ 对象以匹配 `0x26` 控件 ID。

### 7.4 `LkmLayoutModeMngrIF::GetLayoutMode` 是单参数 `static` 函数
- **现象**：早期钩子写成 `(void *self, int dev)` 导致 `dev` 读到寄存器 `r1` 脏值，图标时有时无且不得不维护 `isWidgetAvailable` 白名单。
- **解决**：改为 `int hook(int dev)` 后，`M` 与卡信息 `->1 JPEG ...` 稳定显示，且 `FORCED_ID` 归零，完全移除硬编码图标白名单。

### 7.5 `0x29` 上电池图标约 2.7 秒后自动消失
- **现象**：切到 `0x29` 时电池与百分比在 `t=1s` 正常显示，但在 `t=2.40s~2.99s` 永久消失（原厂 `0x26` 正常常亮）。
- **根因**：`viewUnified2.so` 在 `0x004bf7b6`、`0x004bf7d8`、`0x004bfa24` 处直接读取模型属性 `0x171`，见到 `4/5` 就调用 `LayoutableWidgetBase::setDispState(0)` 隐藏电池图标与 `%`。
- **解决**：通过 `skip_mask` 单测锁定 `mask=2`（上述 3 处），仅在 `g_dual_has_v2 && g_dual_enabled && g_real_mode == 4` 时跳过 `state == 0`。

### 7.6 `libObj.so` `getResID` GOT (`0x0121a5c0`) 双模块冲突
- **根因**：`a7r3_disp_state.c` 与 `a7r3_dual_hud.c` 此前同时挂钩 `0x0121a5c0`，后安装的覆盖先安装的并导致退出时泄漏。
- **解决**：由 `a7r3_dual_hud.c` 独占 `0x0121a5c0` 并转发 `a7r3_disp_state_on_res(res)`；`a7r3_disp_state.c` 专注维护 `g_left_bar` 与 `master_camera.uxc + 0x7cd5`（`500 → 430`）COW 补丁。

### 7.7 `ACT_AudioLevelMeter` 跨线程调 `setLocalPos` 崩溃/失效
- **解决**：`a7r3_audio_pos.c` 在 `viewUnified2.so + 0x008b2a90`（UI 线程）追踪最多 8 个实例的原坐标并同步位移/还原，绝不跨线程调用 `Widget::setLocalPos`。

