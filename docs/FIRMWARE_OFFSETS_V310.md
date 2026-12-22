# Sony ILCE-7RM3 (A7R3 v3.10) 互操作性地址偏移与协议笔记

> **合规声明**：本文档仅为纯内存软件互操作性研究与二次开发整理的**内存偏移笔记与协议签名**，不含任何源自原厂固件的二进制代码、镜像或受版权保护的静态资源。所列参数已在 **ILCE-7RM3 / 固件 v3.10** 上实测校验，切勿套用于其他固件版本或未经验证的机型。

---

## 1. 系统基础库 (`libc` / `libdl`) 与物理显存

| 模块 / 资源 | 符号 / 角色 | 偏移 / 物理地址 | 说明 |
| --- | --- | --- | --- |
| `/lib/libc-2.11.2.so` | SVC 系统调用跳板 | `+0x00024F78` | 远程 `ptrace` 执行 `mmap2`/`munmap`/`cacheflush` |
| `/lib/libdl-2.11.2.so` | `dlopen` (Thumb) | `+0x00000BC9` | 远程加载 `/tmp_bt/addon_ram*.so` |
| `/lib/libdl-2.11.2.so` | `dlerror` (Thumb) | `+0x00000E05` | 诊断加载失败原因 |
| 物理内存 `/dev/mem` | `A7R3_PA_RENDER` | `0x202E0200` | `640×480 RGBA4444`，8×8 Morton Z-order，Y 轴翻转 |
| 物理内存 `/dev/mem` | `A7R3_PA_FLIP_A` | `0x23A80000` | `640×480 RGBA4444`，线性行优先，正向 |
| 物理内存 `/dev/mem` | `A7R3_PA_FLIP_B` | `0x23B16000` | `640×480 RGBA4444`，线性行优先，正向 |
| 物理内存 `/dev/mem` | 相册回放 UYVY 3 槽环 | `0x3A800000` / `0x3AC00000` / `0x3B000000` | `1920×1080 UYVY`（行距 `3840 B`，每槽 `4 MB`）；当前槽由 VPH `0xF3441000` `+0x200/+0x500` 的 `+0x00` bit1 与 `+0x20` 基址（`& ~0xFFF`）指示 |
| 物理内存 `/dev/mem` | 实时取景 UYVY 缓冲池 (`DMM type 0x00030700`, `ext 003f..0044`) | `0x240C5200 + k*0x000CB800` (`k=0..5`) | 实机实锤：6 槽地址池中 DMM 动态激活 4 槽（例如 `003f/40/43/44` 或 `0041..0044`），每槽 `0x000CB700`（`833,280 B`），含 3 级标准 UYVY 金字塔：`+0x000000` `640×426`（3:2 有效画面，行距 `1280 B`，容器 `640×480×2 = 0x096000 B`，尾部 `426..479` 行为粉色 `U/V≈175` 填充）；`+0x096000` `320×213`（3:2 半分辨率，行距 `640 B`，容器 `320×240×2 = 0x025800 B`；16:9 为 `320×180`，4:3 为 `320×240`）；`+0x0BB800` `160×106`（1/4 分辨率，`160×120×2` 容器） |
| 物理内存 `/dev/mem` | 视频模式实时取景 UYVY 双缓冲 (`DMM type 0x80203264`, `ext 0017` SRAM) | `0xFE060000` / `0xFE07FE00` (`0x00044000`) | 实机实锤：视频模式下 `0x00030700` 停止写入，片上 SRAM 双槽活跃（每槽 `0x0001FE00` = `17 × 240 × 16 × 2 B`，17 个 16 行纵列条带转置布局的 UYVY `240×272`，由 `a7r3_lv_wave` 解包重采样至 `320×180`） |
| 物理内存 `/dev/mem` | `VPH_CCM_PAGE_PA + 0x300` | `0xF3445300..0xF3445314` | CXD90045 VPH 输出 3×3 CCM MMIO（LCD 与 EVF 共用，11-bit Q2.9，`M_out = (M_rel × M_stock + 256) >> 9` 保留原厂标定，离线已核验，待实机测） |
| 物理内存 `/dev/mem` | `VPH_DEV_PAGE_PA + 0xA8C` | `0x04399A8C` | RTOS 当前活动显示设备 ID（`av-cam.bin 0x7a0982`：`0/1/2 = Rear LCD / 待机`，`3/4 = OLED EVF`；仅 `dev <= 2` 时读写 VPH CCM） |

> `/dev/mem` 必须以 `O_RDWR | O_SYNC`（ARM Linux `0x101002`）打开；系统调用号 `SYS_FUTEX = 240`，`FUTEX_WAIT_PRIV = 128`，`FUTEX_WAKE_PRIV = 129`。

---

## 2. `libObj.so` 偏移表

> **重要提醒**：`libObj.so` 的第二个 `PT_LOAD`（RW 数据段，涵盖虚表和 `.got`）在内存中的虚拟地址比文件偏移多 **`+0x8000`**（例如虚表文件偏移 `0x011fe15c` 对应的运行时内存偏移为 `0x0120615c`）。下表均为**运行时相对于 `libObj.so` 基址的偏移**：

| 符号 / 用途 | 类型 | 相对基址偏移 | 来源模块 |
| --- | --- | --- | --- |
| `ioctl` | GOT 槽 | `0x0121cad0` | `a7r3_fb.h` |
| `osal_rcv_msg_tmo` | GOT 槽 | `0x0121c8c0` | `a7r3_input.c` |
| `osal_free_msg` | GOT 槽 | `0x0121c7a8` | `a7r3_input.c` |
| `osal_valloc` | GOT 槽 | `0x0121c35c` | `a7r3_input.c` |
| `osal_snd_msg` | GOT 槽 | `0x0121ca94` | `a7r3_input.c` |
| `InfraInput::GetPhy` | GOT / Real (Thumb) | GOT `0x0121c990` / Real `0x0084b701` | `a7r3_input.c` |
| `InfraInput::GetEv` | GOT / Real (Thumb) | GOT `0x0121ac2c` / Real `0x0084c765` | `a7r3_input.c` |
| `s_InfraTp` 指针 | 全局指针 | `0x012d4ebc` | `a7r3_input.c` |
| `s_InfraInput` 指针 | 全局指针 | `0x012d4ee8` | `a7r3_input.c` |
| `TextSprite::SetString(res_id)` | GOT / Real (Thumb) | GOT `0x0121aa9c` / Real `0x005dbe09` | `a7r3_entry_cert.c` / `a7r3_native_tab7.c` |
| `TextSprite::SetString(utf8)` | Real (Thumb) | `0x005dbfa1` | `a7r3_entry_cert.c` / `a7r3_native_tab7.c` |
| `GEN_Icon::setScalingFlag` / `setImageFilter` | Real (Thumb) | `0x003cfc4f` / `0x003cfe91` | `a7r3_native_tab7.c`（缩放 105×66 → 91×66） |
| `ResourceManager::getImageSize` | Real (Thumb) | `0x005c63e5` | `a7r3_native_tab7.c`（查询资源像素尺寸） |
| `getResID` | GOT / Real (Thumb) | GOT `0x0121a5c0` / Real `0x00798d31` | `a7r3_dual_hud.c` |
| `RecDtor` | GOT / Real (Thumb) | GOT `0x0121a51c` / Real `0x00798d23` | `a7r3_dual_hud.c` |
| `ResourceLayoutParser` 调用返回点 | Text 返回地址 | `0x0059feca` | `a7r3_dual_hud.c` |
| `PlayStillSingle` | GOT | `0x0121b818` | `a7r3_pb_focus.c` |
| `ObjStillRecorder::ParseRecCntInfoPinCommand` | vtable 槽 / Real (Thumb) | Slot `0x0120615c` / Real `0x008640fd` | `a7r3_shutter_sfx.c` |
| `MWF::ObjMsg::GetMessageId` | GOT | `0x0121c040` | `a7r3_shutter_sfx.c` |
| `MWF::ObjMsg::GetParam` | GOT | `0x0121b470` | `a7r3_shutter_sfx.c` |
| `Backup_read` | GOT | `0x0121c0c0` | `a7r3_shutter_sfx.c` |
| `WidgetSystem::sys_getInstance` | Real (Thumb) | `0x005cc8b9` | `a7r3_perf_fix.c`（`frameStep` 字段位于 `ws + 0x480`） |
| `InputService::SetKeyRepeat` | Real (Thumb) | `0x003c0e01` | `a7r3_perf_fix.c` |
| `WidgetCmnAnimate::startAnimate` / `initAnimate` | GOT / Real (Thumb) | `init` GOT `0x0121aff8` / Real `0x003d6081`、`0x003d63b3` | `a7r3_perf_fix.c`（动画帧数位于 `self + 0x170`） |
| `GEN_FlexItemMove::requestAnimation` | Real (Thumb) | `0x004085f9` | `a7r3_perf_fix.c`（动画帧数位于 `self + 0x170`） |
| `GEN_GridList::reqScrollTo(dir)` / `reqScrollTo(iib)` / `setScrollAreaPos` | GOT / Real (Thumb) | `setArea` GOT `0x0121af24` / Real `0x003d6ae7`、`0x003d8dcb`、`0x003d756d` | `a7r3_perf_fix.c`（滚动插值系数 `fitInterpRate` 位于 `self + 0x364`） |

---

## 3. `viewUnified2.so` 与 `libmpr.so` 偏移表

### `viewUnified2.so`

| 符号 / 状态变量 | 类型 | 相对基址偏移 | 备注 |
| --- | --- | --- | --- |
| `CmnViewSettingNode` 活动菜单树根 | 全局对象 (`40 B`) | `0x00a51c60` | 原生 `count = 6`，可扩展为 `7`（`a7r3_native_tab7.c`） |
| `PAS_MenuListTab` 更新虚表槽 | vtable `+0x1ac` / Real | `0x008bcb7c` / `0x0056ef3d` | 后置摆放第 7 槽与重设底框 `0x020cc146`（底框 `+0x960`, 图标 `+0x1840`, 前景 `+0x2720`） |
| `PAS_MenuListTab` 控件布局 / 行数查询 | 内部函数 (Thumb) | `0x0056d71b` / `0x0056d5c3` | `place_wgt` / `getCurPageRowCount(self, cat, page)` |
| `PAS_MenuListTab` 导航目标槽 (`vptr 0x8bc9d0`) | vtable `+0x1b0` / `+0x1b4` | `0x008bcb80` (`0x56e69b`) / `0x008bcb84` (`0x56e653`) | `a7r3_menu_touch.c`（行/大类一步直达，无 `.text` 改写） |
| `ViewSettingMenu` (`vptr 0x863890`) | `~D1` / `~D0` / `onEvent` | `0x008638b0` (`0x207515`) / `0x008638b4` (`0x207581`) / `0x0086397c` (`0x210b31`) | `state @ +0x04`, `level @ +0x130`, `cat/page/row/opt @ +0x134..+0x140` |
| `PAS_MenuListPopup` 子对象与计数 | 偏移 / Real (Thumb) | `mlt+0x0f7c8` (`max_vis +0x15ac8`, `top +0x15ad4`, `open +0x15ad6`) / `0x0053be95` | 弹窗可见窗口偏移、开关标志与选项数查询 |
| `PAS_MenuListCategorizedItem` (`vptr 0x8bf088`) | vtable `+0x1ac` / `+0x1b0` | `0x008bf234` (`0x57dcc9`) / `0x008bf238` (`0x57d5cd`) | 自定义按键列表（`rows @ +0x1c8`, `row @ +0x1d0`） |
| `PAS_MenuListGroupedItem` (`vptr 0x8b41e0`) | vtable `+0x1ac` / `+0x1b0` | `0x008b438c` (`0x53871d`) / `0x008b4390` (`0x5384f5`) | 功能分配页（`rows @ +0x1c4`, `row @ +0x1cc`） |
| `PAS_MenuDataSelectBelt` / `Caution` 标志 | vptr / 全局状态字 | `0x008b3ad0` / `0x00a6cd2c` (bit 14 = `0x4000`) | 白平衡滚轮基类 / 原厂「不可设定」提示标志 |
| 第 7 大类与顶栏复用图标资源 ID | `.uxc` 资源常量 | 底框 `0x020cc146`、前景 `0x0205cb79`、底色 `0x0205d9b5/b7/b4` | `GEN_Icon::setImage (vtable +0x104)` |
| `CmnViewProcessDataMgr` guard / inst / vptr | 全局单例 | `0x00a48b0c` / `0x00a48b10` / `0x00867ae0` | 槽位 `getValue(+0x0c)`, `isGray(+0x24/+0x2c)`, `isDis(+0x34/+0x38)`, `setVal(+0x44)`, `exec(+0x54)` |
| `CmnViewProcessDataMgr` guard / inst | 全局指针 | `0x00a48b0c` / `0x00a48b10` | `a7r3_entry_cert.c` |
| `CertificationLogo` getter (Thumb) | 函数 | `0x003ec7b9` | `proc_id = 0x10f` |
| `CertificationLogo` guard / inst | 全局指针 | `0x00a6f380` / `0x00a6f384` | `a7r3_entry_cert.c` |
| `CertificationLogo` 原 vtable | `.data.rel.ro` | `0x0088d850` | 槽位：`GRAY=+0x38`, `DIS=+0x48`, `EXEC=+0x68` |
| 原生认证标识文本资源 ID | 资源常量 | `0x0204ecba` / `eb` / `ec` | 标题 / 提示 / 确认弹窗文案 |
| `UserGetLayoutMode` | GOT / Real / Gate1 返回点 | `0x008cd0fc` / `0x0029c411` / `0x001ae78c` | `a7r3_dual_hud.c` |
| `Level` 视图路由虚表槽 | Slot / Real (Thumb) | `0x008602d4` / `0x0017a0b1` | 控件 ID `0xc96d8ddc` -> `0xd1153927` |
| `RES_ID_LEVEL_OUTER` | 布局资源 ID | `0x02008029` | 外层水平仪布局 |
| `ViewSinglePb` vtable `DTOR1` / `DTOR2` | Slot / Real | `0x00861990` (`0x1ead39`) / `0x00861994` (`0x1ead81`) | `a7r3_pb_focus.c` |
| `ViewSinglePb` vtable `OPEN` / `CLOSE` | Slot / Real | `0x00861a40` (`0x1f5a7b`) / `0x00861a44` (`0x1f5b05`) | `a7r3_pb_focus.c` |
| `ViewSinglePb` vtable `EXIT` | Slot / Real | `0x00861a54` (`0x1f79bd`) | `a7r3_pb_focus.c` |
| `GetDispType` | GOT / Real (Thumb) | `0x008cc9d4` / `0x003cdc45` | `a7r3_pb_focus.c` |
| 回放状态字节 | 全局标志 | `CUR_PB_BASE=0x00a6cd2c`, `ENLARGE=0x00a6cd36`, `MOVIE=0x00a6cd53`, `GROUP_STAT=0x00a6e1e8`, `CONT_GRP=0x00a6e1e9` | `a7r3_pb_focus.c` |
| `PerfFix` UI 60fps 7 处 GOT 槽 | GOT 槽（`.plt[0]=0x00152c38`） | `SetKeyRepeat` `0x008cb014`, `startAnim` `0x008cb654`, `initAnim` `0x008cbae8`, `flexAnim` `0x008ccf14`, `gridDir` `0x008ccb28`, `gridArea` `0x008cba2c`, `gridIib` `0x008cc2c4` | `a7r3_perf_fix.c`（实机已验证） |
| 1/4 屏 LUT 侧边浮窗（纯帧缓冲） | 帧缓冲合成 | `flipA`/`flipB`/`render` (`168×416 @ y=32`, 左 `x=0` / 右 `x=472`) | `a7r3_lut_view.c` + `a7r3_fb.c` (`a7r3_fb_panel_*`)：零原生视图劫持，竖排显示 LUT 名与 6 项参数，自动保存与恢复底层原生像素 |

### `viewUnified7.so`（白平衡专用设置页）

| 符号 / 字段 | 类型 | 相对基址偏移 | 备注 |
| --- | --- | --- | --- |
| `ViewWhiteBalance` (`vptr 0x07dd10`) | `~D1` / `~D0` / `onEvent` | `0x0007dd30` (`0x2a6f9`) / `0x0007dd34` (`0x2a741`) / `0x0007ddfc` (`0x2d851`) | `state @ +0x04`, `belt 指针 @ +0x194` |
| `PAS_MenuDataSelectBelt` 内部状态 | 成员偏移 | `list_num @ +0x0af8`, `raw_pos @ +0x0b18` | `list_num = 18`, `cur_pos = raw_pos % 18` |

### `libmpr.so`

| 符号 | 类型 | 相对基址偏移 | 备注 |
| --- | --- | --- | --- |
| `&(s_FeaCore)` 字面量指针 | 指针 | `0x00874b4c` | `a7r3_pb_focus.c` |
| `FeaCore` 原 vptr | vtable | `0x00a0af20` | 拷贝 14 字，替换槽 +7 (`+0x1c`) |
| `FeaCore::SendCallback` (Thumb) | Real | `0x0050c675` | 拦截 `0x40000022` / `0x40000085` |
| `PlayStillSingle` (Thumb) | Real | `0x00881889` | 提取回放 EXIF 缓冲区 |
| `_ZTV17xavcIfo_M4MainRec` + 8 | vtable | `0x00b3fbb8` | MP4 封装虚表；与 `M4Rec` 同处 `0xb3f000` 4KB 页，`a7r3_hevc_mux.c` |
| `_ZTV13xavcIfo_M4Rec` + 8 | vtable | `0x00b3fd08` | 同上，录制/回放两条封装路径都要改 |
| `xavcIfo_CommonRec::SetRecAttribute` (3 参, Thumb) | Real | `0x008fc519` | 虚表槽 `+0x08`；`attr[2]` 为编码类型（`3=AVC`、`0x0f=HEVC`） |
| `xavcIfo_CommonRec::SetRecAttribute` (2 参, Thumb) | Real | `0x008fc4b9` | 虚表槽 `+0x0c` |
| `AddVideoParamSet` / `AddSeqParamSet` / `AddPicParamSet` (Thumb) | Real | `0x008fbfb5` / `0x008fbf29` / `0x008fbe9d` | 虚表槽 `+0x34` / `+0x38` / `+0x3c`，仅用于安装前校验虚表未被改动 |

---

## 4. `libBizFw.so`（音频 `AdfCh` / 异步数据流 / `DmmCh` / 物理内存）

| 类 / 接口 | 偏移 (Thumb) | 常量 / 备注 |
| --- | --- | --- |
| `DataflowInfraCh::sndAsyncDataflowMsg` | `0x00033a29` | 异步消息投递，无 200ms 阻塞 |
| `AdfCh` ctor / dtor | `0x0003a9d1` / `0x0003a399` | `ADF_UNIT_ID = 0x2b`, `ADF_DEST_ID = 0x0058003f` |
| `AdfCh::SysSetTable` | `0x0003b29d` | `APP_UNIT_TYPE = 0x00070817`, `CUSTOM_KIND_ID = 9` |
| `AdfCh::SysSetPath` | `0x0003b3f5` | `path = 3` 为机身扬声器有效通路（`1` 会静音） |
| `AdfCh::SysRequest` | `0x0003b509` | 同步接口（耗时 ~186–205 ms，仅作参考） |
| `AdfCh::SysSetVolume` | `0x0003b62d` | 调节音量 |
| `DmmCh` ctor / dtor / alloc / open / close / free | `0x35ba9` / `0x35b55` / `0x35c19` / `0x35f31` / `0x36039` / `0x36131` | 物理 DMA 音频缓冲句柄管理 |
| `AvbbcPhycMem` ctor / getlog / dtor | `0x0003179d` / `0x000315f5` / `0x00031715` | 物理地址映射到进程虚拟地址 |

### 异步 ADF IPC 消息结构（用于 `sndAsyncDataflowMsg`）

```c
// 设置音频通路消息 (size = 12)
struct adf_setpath_msg {
    uint16_t magic;  /* 0x2004 */
    uint16_t cmd_id; /* 0x0202 */
    uint16_t size;   /* 12 */
    uint16_t ver;    /* 1 */
    uint8_t  path;   /* 3 = 扬声器 */
    uint8_t  pad[3];
};

// 异步触发播放消息 (size = 16)
struct adf_sysreq_msg {
    uint16_t magic;   /* 0x2004 */
    uint16_t cmd_id;  /* 0x0203 */
    uint16_t size;    /* 16 */
    uint16_t ver;     /* 1 */
    uint8_t  req;     /* 1 = START */
    uint8_t  reserve; /* 0 */
    uint8_t  kind_id; /* 内置 0..8 或自定义 9 */
    uint8_t  pad;
    uint32_t loop;    /* 0 = 单次播放 */
};
```

> **Sony ADF 32 字节 BFP 块格式**：采样率 `24000 Hz` 单声道；每块 32 字节描述 31 个采样点——`byte[0]` 低 4 位为左移指数 `lo ∈ [0..8]`（高 4 位 `0` 表示直接 BFP PCM 帧），`byte[1..31]` 为 31 个有符号 `int8_t` 量化值 `q ∈ [-127..127]`；总长度按 64 字节（偶数个块）对齐，最大注册缓冲 `32768` 字节（约 `0.68 s`）。

---

## 5. `libInfraFsys.so`（SD 卡 PrFILE2 LFN 与 TNTFS）

| 符号 | 偏移 / GOT | 作用 |
| --- | --- | --- |
| `Fsys_GetMountDrives` | `0x00017d71` | 枚举已挂载盘符位掩码 |
| `fsys_GetDriveInfoFromPath` | `0x00016af1` | 获取指定盘符 `drv` 对象 |
| `fsys_GetDeviceMutexId` / `fsysDep_UnlockDevice` | `0x00016a11` / `0x00024f09` | 加解锁设备互斥量（`drv + 0x954`） |
| `fsysDep_SetContext` | `0x0002501d` | 绑定线程文件系统上下文 |
| `PrFILE_fsfirst` / `PrFILE_fsnext` | `0x0002033d` / `0x00020531` | 支持长文件名目录枚举（绕过 8.3 限制，`findInfo` 需 `>= 0x828` 字节） |
| `pf2_fopen` / `pf2_fread` / `pf2_fwrite` / `pf2_fsync` / `pf2_mkdir` / `pf2_fclose` | `0x0002cb85` / `0x0002cc31` / `0x0002cd75` / `0x0002cd55` / `0x0002cf71` / `0x0002c9f9` | 长文件名文件读写与建目录（FAT/PrFILE2） |
| `mcmn_drv_tntfs_fopen/fread/fwrite/fsync/mkdir/fclose` GOT | `0x0006b698` / `0x0006b8b8` / `0x0006b9d0` / `0x0006bd90` / `0x0006bf34` / `0x0006b7e4` | exFAT/TNTFS 驱动 GOT 兜底（直调见 `libInfraMediaCommon.so`：`0x1aa89/1ac6d/1ad51/1aef5/1a0a1/1abb1`） |

---

## 6. Backup 参数 ID 与 OSAL 输入按键码

### Backup IDs（经 `libObj Backup_read` 线程安全读取）

| Backup ID | 含义 | 值域 |
| --- | --- | --- |
| `0x01070b2c` | 静音拍摄（电子快门） | **`2 = 开启（ON）`，`1 = 关闭（OFF）`** |
| `0x002b0022` | 对焦锁音音量 (`BEEP_ID_FORCUSLOCK`) | 参考 `a7r3_shutter_sfx.c` |
| `0x002b002a` | 电子快门提示音音量 (`BEEP_ID_KASHA`) | 参考 `a7r3_shutter_sfx.c` |

### OSAL 队列与物理键码 (`a7r3_input.h`)

- `QID_INPUT_MAIN = 0x007a0020`（实体按键/传感器事件）
- `QID_TP_MAIN = 0x007b0026`（电容触屏原始坐标）

| 常量 | 键值 | 说明 |
| --- | --- | --- |
| `A7R3_KEY_UP` / `DOWN` / `LEFT` / `RIGHT` | `0x003` / `0x030` / `0x015` / `0x1af` | 十字方向键 |
| `A7R3_KEY_ENTER` / `MENU` / `FN` | `0x1ac` / `0x1ab` / `0x7095` | 中央确认键 / MENU 键 / Fn（大类切换） |
| `A7R3_KEY_C1` / `C2` / `C3` / `C4` | `0x0066` / `0x70e7` / `0x70ec` / `0x01f8` | 自定义键 C1/C2/C3/C4(删除键)（竖拍手柄 `0x70dd`/`70ed`/`70ee`） |
| `A7R3_KEY_S1` / `A7R3_KEY_S2` | `0x01f1` / `0x00a7` | 快门半按对焦 (`KEY_TACT_LOCK`) / 快门全按触发 (`KEY_TACT_CAP`) |
| `A7R3_KEY_REMOTE_S1` / `REMOTE_S2` | `0x1a00000d` / `0x1a00000e` | 遥控快门半按 (`KEY_REMOTE_S1`) / 全按 (`KEY_REMOTE_S2`，`table_id=0x1a`) |
| `A7R3_KEY_EV_DIAL1` / `EV_DIAL2` | `0x70d2` / `0x70d3` | 物理曝光补偿拨盘 |
| `A7R3_KEY_EYE_CONTACT` / `FINDER_LCD` | `0x708b` / `0x708f` | EVF 眼传感器 / 取景器屏幕切换 |
| `A7R3_KEY_EVF_OPEN` / `CLOSE` / `PANEL_TILT` | `0x01d5` / `0x01d6` / `0x70ef` | 取景器与翻转屏状态事件 |

---

## 7. `viewUnified2.so` 对焦步进、对焦模式与快门拍摄接口（包围对焦）

| 符号 / 内部辅助函数 | 偏移 (Thumb) | 作用与参数 |
| --- | --- | --- |
| 离散单步近焦（`model/CAMERA` `0xbf`, `Param 0x62e = 0` → `0x6530` `VALUEID_STEP_FOCUS_DIR_NEAR`） | `0x002bc0ed` | `void (*)(void)` |
| 离散单步远焦（`model/CAMERA` `0xbf`, `Param 0x62e = 1` → `0x6530` `VALUEID_STEP_FOCUS_DIR_FAR`） | `0x002bc139` | `void (*)(void)` |
| `CmnViewModelWrpCameraWPHFocusDrive::setFocusWaterHousing` | `0x002e8ded` | `void (*)(int spd, int dir)`（`r0=spd` → `Param 0x162`，`r1=dir` (`0=Near`/`1=Far`) → `Param 0x161` → `model/CAMERA cmd 0x19` → `MSGID_FOCUS_DRIVE_CMD 0x650a` → LIRO `0x4027`） |
| `CmnViewModelWrpCameraFocus::getFocusMode` | `0x003d19ad` | `int (*)(void)`（`1 = MF`） |
| `CmnViewModelWrpCameraFocus::setFocusMode` | `0x003d190d` | `void (*)(int mode)` |
| `CmnViewModelWrpCameraFocus::getFocusDistance` | `0x003d1c25` | `int (*)(void)`（查询 `ModelFocus` `@M00B` `Param 0x10a`） |
| `CmnViewModelWrpStlRecCapture::sircsCapture` | `0x003ce43f` | `void (*)(void)`（设置 `Param 0x265=0`，仅在开启红外遥控接收时有效） |
| `CmnViewModelWrpStlRecCapture::startStillCapture` / `stopCapture` | `0x003ce3f1` / `0x003ce579` | `void (*)(int)`（`startStillCapture(0)` 省略 `Param 0x265` 默认常规快门 `1`；`stopCapture(1/4)` 将 `arg0` 写入 `Param 0x265` 结束本次触发） |
| `CmnViewModelWrpStlRecCapture::StartStillCaptureFromUMRem` | `0x003ce731` | `void (*)(void)`（设置 `Param 0x109=0`, `Param 0x265=4` 触发连拍/遥控风格快门，配合 `stopCapture(4)` 释放） |
| `CmnViewModelWrpStlRecCapture::captureStatus` | `0x003ce6e1` | `int (*)(void)`（`0` = 空闲，非 0 = 拍摄中） |

---

## 8. `libObj.so` / `libmpr.so` 原生连拍组显示接口（包围对焦照片分组）

| 模块 / 符号 | 偏移 / GOT | 作用与签名说明 |
| --- | --- | --- |
| `libObj.so` `.plt[0]` lazy stub | `0x000fc3dc` | 冷启动未首次解析前 `R_ARM_JUMP_SLOT` 的默认初值 |
| `libObj.so` `MprIf::PreRegisterDcfContentSync(..., MPR::CategoryType, ulong, bool*)` GOT | `0x0121b5a8` | 拦截 `ObjStillRecorder` 写卡预注册，强制将第 7/8 实参（`[sp+0x10]=groupType`、`[sp+0x14]=groupId`）改写为同组编号；`MPR::CategoryType::Continuation = 1` |
| `libObj.so` `MprIf::EndContentGrouping(MprIf::EndContentGroupingParam*)` GOT | `0x0121bc9c` | 包围对焦进行期间屏蔽中间自动合组；参数结构体为 3 word：`{ mmgr_id, cat_type, group_id }` |
| `libObj.so` `MprIf::WriteStill(WriteStillParam*, StillInfo*, ulong)` GOT | `0x0121c1dc` | 写卡参数为每槽 `0x40` 字节的 `WriteStillParam` 数组：`+0x0c CategoryType`（`1=CONTINUATION`）、`+0x10 burst_seq`（从 `1` 起）、`+0x14 burst_total`、`+0x18 mmgr_id` |
| `libmpr.so` `MprIf::PreRegisterDcfContentSync(..., MPR::CategoryType, ulong, bool*)` | `0x00882059` (Thumb) | 真实 DCF 预注册入口（透传给 `AviDb::PreRegisterDcfContentSync`） |
| `libmpr.so` `MprIf::EndContentGrouping(MprIf::EndContentGroupingParam*)` | `0x0087caa1` (Thumb) | 包围对焦全序列拍完后，按记录的 `(mpr_if, mmgr_id)` 槽位显式提交结组（支持单卡/双卡同步写卡） |
| `libmpr.so` `MprIf::WriteStill(WriteStillParam*, StillInfo*, ulong)` | `0x0087ca03` (Thumb) | 真实写卡入口（写入 `WriteStillParam` 连拍组序号与总张数） |

---

## 9. H.265 (HEVC) 4K 录制通路（RTOS 编码器 + `libmpr.so` MP4 封装）

实机验证来自**探针路线**（`a7r3_hevc_probe.ko` + `probe_hevc_mpr.so`）：4K XAVC S 录出 H.265 60 Mbps `hvc1` MP4，
电脑可正常播放，机内回放提示「无法显示」。本节记录的**整合路线**（`a7r3_fl4.ko` + `a7r3_hevc_mux.c` + 菜单开关）
已编译通过，尚未上机验证。两条路线都只做加法：默认 H.264 原厂，H.265 是新增可选项。

### RTOS 侧（`av-cam.bin`，基址 `0x635c6000`）

| 项 | 值 | 说明 |
| --- | --- | --- |
| Imola `set_config_param` 调用点 | VA `0x639e2608` / 文件 `0x41c608` | `a7r3_fl4.c` `VID_CFG_VA`，第 5 个视频补丁位 |
| 原函数续跑地址 | `0x41c614` (Thumb) | `video_cfg_orig_trampoline`：`r0 += 0x6e0` 后跳回 |
| 配置结构 | `0x88` 字节 | `+0x08` u16 宽、`+0x0a` u16 高、`+0x14` u32 `stype`、`+0x34` u32 码率行号 |
| `stype` | `4`（XAVC S 4K AVC）→ `0x0e`（HEVC_MP4） | 只改 `stype` 与码率行号，其余字段原样拷贝 |
| 码率行号 | `0x0b`(100M) / `0x0c`(60M) → 强制 `0x0c` | 仅接受 3840x2160 且行号为这两个之一 |
| HEVC 配置行指针 | `enc_obj + 0x7e4` | 为 0 说明固件没有 HEVC 行，回落原始 AVC 配置 |

### 用户态侧（`libmpr.so`）

`a7r3_hevc_mux.c` 只包 `SetRecAttribute` 两个槽（`+0x08` / `+0x0c`），把 `attr[2]` 从 `3`(AVC) 改为 `0x0f`(HEVC)；
VPS/SPS/PPS 三个槽保持原函数，只参与安装前虚表校验。页保护 `RWX → RX` 对称恢复，安装/卸载成对。

### 同步契约（改动时必须保持）

1. 编码侧与封装侧必须同时生效。内核用 `a7r3_hevc_active` 记录「上一次配置是否真的转成 HEVC」，
   用户态经 `A7R3_VID_CMD_HEVC_STATE`(3) 查询，只有为 1 时才改 MP4 属性。
2. `a7r3_video_mod.c` 先装封装钩子，再下发 `A7R3_VID_FLAG_HEVC`；装钩子失败则把选项回落 H.264，同一次下发即按 H.264 生效。
3. 总开关关闭、`reset`、模块卸载都先卸封装钩子再 unhook 内核，避免「编码 AVC / 封装 HEVC」的坏文件。

### 菜单位置

拓展菜单 → 视频增强 → 第 5 项「视频编码」：`PROC_ID_EXT_VID_CODEC 0x7f28`，字符串 `0x7f01026a/6b`，
选项基址 `0x7f0102a0`（2 项：H.264 原厂 / H.265 4K 60M）。`PROC_ID_EXT_MAX` 已随之抬到 `0x7f28`。
需先开启视频增强总开关，否则该选项不生效。

### 已知限制

- 机内回放「无法显示」，电脑播放正常。回放期 `dec_start` 参数里没有宽高，怀疑 VPS/SPS/PPS 未从 `hvcC` 取到，**尚未定位**。
- 播放 proxy 曾出现黑屏卡死，未复现定位。
- 只覆盖原厂 4K XAVC S 100M/60M 两档；其他分辨率或档位不满足转换条件，保持原厂 H.264。

---

## 10. 追焦引擎（BT → STAPLE）、动物模式互斥与跨机型对比

### BT → STAPLE 纯内存追焦替换（拍照 + 视频均已实机验证）

- 内核控制字：`A7R3_LUT_FD_STAPLE = 0x7E63`（见 `src/kmod/a7r3_staple_data.h`、`a7r3_fl4.ko`、`a7r3_staple.ko`）。
- 菜单开关：拓展菜单 第 3 页第 6 项「STAPLE 追踪增强」，`PROC_ID_EXT_STAPLE = 0x7f3d`，字符串 `0x7f010440 / 0x7f010441`（当前 `PROC_ID_EXT_MAX = 0x7f4b`，以 `src/modules/a7r3_native_tab7.c` 为准）。
- 实机验证记录：拍照实时取景（`human_hits=32906`，环状轨迹实时跟随移动、`err=0`）与视频模式触屏追踪（修复前因 `err=11` 绿框静止、修复后流畅追焦）均已实测通过。
- RTOS 端（`av-cam.bin`，基址 `0x635c6000`）14 处热补丁位（`A7R3_STAPLE_SITES` 13 处 + `0x63b03bd0` 特征回调蹦床 1 处）：
  - `0x63b04904`：`StartMonObject_BT` 调用点 `bl 0x63b036c4` → `bl 0x63b03960`（`StartMonObject_STAPLE`）
  - `0x63b03bd0`：`StartMonObject_STAPLE` 特征回调绑定蹦床；按 `fc_top + 258`（`is_animal`）分流，人像/通用模式继续绑定 `FeatureMonObjForFace`（`0x643aee50`）与 `SequenceMonFace`，动物模式保留 `FeatureMonObjForAnimal`（`0x643aee5c`）与 `SequenceMonAnimal`
  - `0x63b0710c`（2B，`.text`）：`ExecApiStartTrackInit_BT` 入口 `push {r4-r7, lr}`（`f0 b5`）→ `b 0x63b0702c`（`8e e7`，直跳 `ExecApiStartTrackInit_STAPLE`）；避开原 `.data` API 表 `0x646f980c` 在休眠/开关机 `liro resume` 重建后被刷回 `0x63b0710d` 导致混合态 `-22` 置灰的问题
  - `0x63b0685e`：`CancelTracking`（消息事件 `7 → 10`，目标 `#234 → #236`）
  - 触摸追踪：`0x63b07334`（`#234 → #236`）、`0x63b0ce18`（ev `4 → 6`）、`0x63b0ce7a`（ev `5 → 7`）
  - 人脸交接与重初始化：`0x63b0451a`（`#234 → #236`）、`0x63b0c70e`（ev `6 → 8`）、`0x63b076b6`（`#234 → #236`）、`0x63b0d734`（ev `4 → 6`）
  - 视频模式 `StapleWork` 修复（原版在 `[FCTop + 0x18c] != 1` 即视频 LV 下写 `work_buf_select = 0`，导致 `0x6378937e` 调 `GetStapleWorkE()` 取到 `NULL` / 未打开的 SA 槽 `0x3c` 并返回 `err=11`；强制改为 `r2 = 1` 复用 `CAM INIT` 已打开的 `StapleWork` `0x641fd1e0` / SA 槽 `0x3b`）：
    - `0x63d91a62`（2B）：`movne r2, #0`（`00 22`）→ `movne r2, #1`（`01 22`）
    - `0x63d91bd0`（2B）：`movs r2, #0`（`00 22`）→ `movs r2, #1`（`01 22`）
    - `0x63d9250a`（2B）：`movs r2, #0`（`00 22`）→ `movs r2, #1`（`01 22`）

### 拍照点触实时追踪（实验研究备忘，未合入 Tab 7 主线）

> 状态说明：本节对应未合入主线的实验原型代码（暂存于未追踪文件 `a7r3_touch_track.*` / `a7r3_ttrack*`），尚未接线至 `a7r3_fl4.ko` 与 Tab 7。另已查明拍照闭「中心锁定 AF」时失败的已知关键原因：`cam_ctx + 0x85d`（`SET_OBJECT_TRACKING_MODE` / `PID 0x40a6`）为 `0`，以及 `getObjectTrackingStatus()` 关闭态返回 `3` 而非 `0`。

- RTOS 端（`av-cam.bin`，基址 `0x635c6000`）5 处触摸追踪热补丁位（内核控制字 `A7R3_LUT_FD_TTRACK = 0x7E64`，见 `src/kmod/a7r3_ttrack_data.h`、`a7r3_fl4.ko` 及独立可卸载 `a7r3_ttrack.ko`）：
  - `0x63917ff4`（4B）：`bl #0x6391a29c`（`02 f0 52 f9`）→ `movs r0, #0; nop`（`00 20 00 bf`）；跳过 ScanAF 分流，使拍照实时取景下收到的 LIRO `0x3019` 也走 `0x6391a914 -> ExecApiNotifyStartTouch`（`[fc+0x434]=1`）并透传至 `SequenceMonObject_STAPLE`。
  - `0x63b0489a`（2B）：`b #0x63b048d2`（`1a e0`）→ `b #0x63b048a4`（`03 e0`）；`FCTop_Start` 在未开原厂「锁定 AF」且 `o=t=b=0` 时不跳过主体追踪准备分支。
  - `0x63b048bc`（2B）：`cbz r3, #0x63b048d2`（`4b b1`）→ `nop`（`00 bf`）；即使 `sa_smod` 活跃且 `o=t=b=0`，仍继续检查 `[r4+0xf7]` 路径。
  - `0x63b048c4`（2B）：`cbnz r3, #0x63b04900`（`e3 b9`）→ `b #0x63b04900`（`1c e0`）；无条件启动 `StartMonObject_STAPLE`（保留上方 `0x63b04870..0x63b04886` 动物模式直通分支不动）。
  - `0x63d99e2c`（2B）：`cbnz r3, #0x63d99e44`（`53 b9`）→ `nop`（`00 bf`）；`FeatureTouch1::run` 在开启人脸/人眼优先 AF（`PARAMID_FACE_AF_MODE_ACT != 0` 导致 `[FeatureTouch1+0x1c]=1`）时不跳过 `0x63b0d704`（`SetInitMeta`）、`0x63b0d760`（`ExecApiStartTrackInit_STAPLE`）与 `0x63b0d810`（`Send No Face`）。
- 菜单开关（原型设计，**未合入**）：原型曾规划为「触摸实时追踪」`PROC_ID_EXT_TOUCH_TRACK = 0x7f3e`，字符串 `0x7f010442 / 0x7f010443`；主线代码中不存在该符号，`0x7f3e` 现已分配给 `PROC_ID_EXT_CFG_AUTOSAVE`，合入时须另行分配 PROC_ID。启用时同时自动开启「STAPLE 追踪增强」与 `A7R3_LUT_FD_TTRACK`（`0x7E64`）5 处 RTOS 补丁。
- 触发链路（同时挂钩静态照片 `viewUnified2.so` `ViewStlRec` 与视频 `viewUnified4.so` 两条 `.got.plt`）：
  - `viewUnified2.so`（静态照片取景 `ViewStlRec` 主视图，开机常驻，`PT_LOAD #2` `0x0083a528..0x00ab78dc` 为 RW，`.plt[0]` = `0x00152c38`）：
    - `0x008cd39c` / `0x008cb21c`（`.got.plt`）：`doTouchFlexSpotOn` / `doTouchFlexSpotOff`
    - `0x008cb794`（`.got.plt`）：`requestModelExecuteSetAfAreaModeFlex`（触摸返回点 LR：`0x001c3894 / 0x001c57d0 / 0x001c5cbe / 0x001c5fd6 / 0x001c655c / 0x001c72f2 / 0x001c98f0 / 0x001c9d52 / 0x005e6570 / 0x005e6694 / 0x005e6d26 / 0x005e7350`）
    - `0x008cbd40`（`.got.plt`）：`requestModelExecuteSetAfAreaModeExpandedFlex`（触摸返回点 LR：`0x001c5848 / 0x001c5e8a / 0x001c5f58 / 0x001c65b8 / 0x001c7344 / 0x001c9952 / 0x001c9dc0 / 0x005e6474 / 0x005e662a / 0x005e6cbc / 0x005e737a`）
    - `0x008ccb30` / `0x008cd310`（`.got.plt`）：`resetFlexPoints` / `resetExpFlexPoints`
  - `viewUnified4.so`（视频/S&Q 视图，`PT_LOAD #2` `0x002801f4..0x002ab6cc` 为 RW，无 `PT_GNU_RELRO`；懒加载后由 `try_hook_vu4` 通过 `/proc/self/maps` 原子挂钩，`.plt[0]` = `0x0005deec`）：
    - `0x0029f7c4`（`.got.plt`）：`_ZN28CmnViewModelWrpCameraTouchAf17doTouchFlexSpotOnEii`（广域/区/中间触摸对焦入口 `0x000eecca`，在 `getFocusMode()==2` 与 `doAdjustAtBoundaryForSpot` 之后调用，`0x000eed68`）
    - `0x0029ecc8`（`.got.plt`）：`_ZN28CmnViewModelWrpCameraTouchAf18doTouchFlexSpotOffEv`（4 处取消路径：`0x001983ec / 0x00198570 / 0x001a21e2 / 0x001a2292`）
    - `0x0029e804`（`.got.plt`）：`_ZN12CmnViewFocus36requestModelExecuteSetAfAreaModeFlexEiib`（自由点触摸调用返回点 LR `0x000c5b64 / 0x000c648a`，区分摇杆/方向键 `0x000c7748`）
    - `0x0029f054`（`.got.plt`）：`_ZN12CmnViewFocus44requestModelExecuteSetAfAreaModeExpandedFlexEiib`（扩展自由点触摸调用返回点 LR `0x000c59ea / 0x000c62ce`，区分摇杆/方向键 `0x000c789e`）
    - `0x0029f7a8` / `0x0029ee68`（`.got.plt`）：`CmnViewFocus::resetFlexPoints` / `resetExpFlexPoints`（自由点/扩展自由点取消时同步调用 `setTouchModeoff()`）
  - 重定向至 `viewUnified2.so`（与 `A7R4 v1.20` `viewUnified2.so::doTrackingOn` `+0x00578a23` 同构且共用同一 `doAdjustAtBoundaryForSpot` OSD 坐标空间）：
    - `0x00389fb5`（Thumb）：`CmnViewModelWrpCamTracking::doTrackingOn(int x, int y)`（内部调 `CmnViewFocus::doConvertCoordOsdtoYuv` `+0x003dc281` 并 `(v+5)/10`，随后向 `"model/CAMERA"` 下发 `exec 0xb`，含 `0x468=1, 0x319=Point(x,y), 0x1cc=0` → `libObj.so` `MSGID_TOUCH_SCAN_CMD` `0x752c` → `SequenceTouchScanLockOn` → RTOS `0x3019` → `fc_feature_touch` STAPLE）
    - `0x00389e71`（Thumb）：`CmnViewModelWrpCamTracking::getObjectTrackingStatus()`
    - `0x002c4271`（Thumb）：`CmnViewModelWrpCameraTouchMode::setTouchModeoff()`（发送 `"model/CAMERA"` `exec 0xd` → `libObj.so` `MSGID_TOUCH_OFF_CMD` `0x752e`；当追踪激活时随取消路径同步清除）
    - `0x002ce97d` / `0x002ceaa9`（Thumb）：`doTouchFlexSpotOn` / `doTouchFlexSpotOff` 原目标
    - `0x003df325` / `0x003de6e5` / `0x003dfa49` / `0x003de879`（Thumb）：`requestModelExecuteSetAfAreaModeFlex` / `ExpandedFlex` / `resetFlexPoints` / `resetExpFlexPoints` 原目标

### 动物识别模式禁用锁定 AF / 触摸追踪的两层限制

1. **Linux 用户态互斥矩阵（`libObj.so`）**：
   - `+0x00bf28ac..+0x00bf2be0`：当 `VALUEID_DETECTION_TARGET_MODE_ANIMAL_COMMON`（`#2948 = 0x0b84`）生效时，对全部 12 项锁定 AF 参数（`AF_AREA_DEFINITION_TRACKING_*` / `REGISTERED_AF_*` / `ALT_*`）及 `VALUEID_OBJECT_TRACKING_OFF`（`#745`）返回抑制码 `58 (0x3a)` 强迫置 OFF 并变灰。
   - `+0x00bb76e4`、`+0x00bb7804`、`+0x00bbb3ea`、`+0x00bbf0f0`：反向互斥。
2. **RTOS 底层拦截（`av-cam.bin`）**：
   - `0x63daed78`（`isAnimalDetectionTargetMode()`，读 `[0x645f7ff0 + 2160]`）；被 `0x63bb5792`、`0x63bb57e4` 调用拦截追踪。
   - `0x63b0486a..0x63b04886`：`fc_top` 总调度在动物模式下直接启动 `StartMonObject_STAPLE` + `StartMonAnimal` 并 `b 0x63b048d2` 跳过锁定 AF 分支——因为动物眼识别（`sa_aed.bin`，1.08 MB）占用了唯一 1 个 `SequencePool<Staple::SequenceMonObject, 1>` 实例及 ZIMA 资源掩码 `0x80 | 0x200`（与 BT 冲突）。
   - `0x635ceca2`：`Scanless NG because of Animal AF`。
- **Mark / 后续可行性评估**：A7R3 原厂在动物模式下即已通过 `0x63b0486a..0x63b04886` 启动 `StartMonObject_STAPLE` + `FeatureMonObjForAnimal` 独占唯一 STAPLE 槽位。若要实现「动物眼 + 实时追踪同时融合」（ZV-E10/A7M4 级）可行性极低（<15%，连 A7R4 v1.20 亦缺少 `fc_alg_transfer_to_animal.cpp` / `search_region_resolver.cpp`）；若仅做「动物模式下允许解锁锁定 AF，锁定期间暂停动物眼并动态把 STAPLE 槽让渡给通用追踪，取消后恢复动物眼」，纯 RAM 可行性中等（~50–60%），需打通 `libObj.so` 互斥矩阵、`0x63bb5792 / 0x63bb57e4`、以及 `0x63b03bd0` / `SequenceMonAnimal` 单槽动态仲裁并实测 ZIMA 资源无冲突。

### 人眼识别流水线 & 跨机型对比（A7R3 v3.10 vs ZV-E10 v2.03）

- **人眼 / 人脸识别（`SequenceMonFace`）**：`FDT/IRO2G` 硬件初检 + `sa_drt.bin` + `sa_udrt.bin` + `drt_dic.bin` + `EDT` 瞳孔定位 + `sa_dtcf.bin`（眼部相关滤波）+ `sa_smod.bin` + `sa_seg.bin`，完全不占用 STAPLE 槽位。
- **对比 ZV-E10 v2.03（同代 BIONZ X 实时追踪架构，与 A7R4 同源）**：
  - `/usr/sabin/` 下 `sa_staple.bin`、`sa_drt.bin`、`sa_udrt.bin`、`sa_dtcf.bin`、`sa_bayes_tracker.bin`、`sa_bayes_tracker_edge.bin`、`sa_smod.bin` **SHA256 与 A7R3 完全逐字节一致**。
  - ZV-E10 新增 `udrt_dic1.bin`、`udrt_dic2.bin`，以及 `av-cam.bin` 上层交接胶水：`FC/Alg/fc_alg_transfer_to_animal.cpp`、`FC/Alg/judge_tracking_face/fc_alg_judge_tracking_face.cpp`、`FC/aed/search_region_resolver.cpp`、`FC/common/fc_common_tracking_sender.cpp`（`StapleAdjust`）。
- **Mark / 待后续实测：小脸与人眼门限对比（A7R3 v3.10 vs A7R4 v1.20）**：
  - **`EDTSA` 两道硬编码小脸门限**（`<= 39 px @ QVGA 320×240` 直接拒绝，即要求人脸宽 `>= 40 px @ QVGA / 80 px @ VGA`，占画幅宽 12.5%，A7R3 与 A7R4 完全一致）：
    - 上层准入 `DrvEdt::CanStart`：A7R3 `0x63d9627e` / A7R4 `0x63df0144` 均为 `cmp r3, #0x27`（另有节点置信度门限 A7R3 `0x63d9628c` / A7R4 `0x63df0152`: `cmp r2, #2`）；
    - 底层驱动 `EDTSA / idt_edt_start`：A7R3 `0x6377949c` / A7R4 `0x63773e0c` 均为 `cmp r3, #0x27`（报 `[TRK]: [EDTSA] Face size is too small : %d`）；内部按 `40~79` / `80~159` / `>=160 px` 分三档选用 VGA / QVGA / 160 图层。留待后续纯 RAM 同时将两处 `#0x27` 下调（如 `#0x17` = `24 px @ QVGA / 48 px @ VGA`），实测 Core3 眼部检测 SA 固件是否放行或拦截。
  - **`Backup.bin` 调优表对比（`0x00050302`~`0x00050305`，256 B/块）**：
    - `0x00050302`（加载至 A7R3 RAM `0x64631f98`，FDT 金字塔与检测阈值主表）：已开启 VGA `640×480` 双条带切分（`+0xf0 = 1`，`0x63ccaaa2` 硬上限 `640×480`）与全 22 层金字塔（`+0x02 = 0, +0x03 = 22`，最细底窗口 `24 px @ VGA`）；A7R3 与 A7R4 的 FDT 检测阈值区逐字节完全相同，整块仅 `+0xe0` 差 1 字节（A7R3=`8` vs A7R4=`3`，在 `0x63b00338` / `0x63b00504` 控制人脸与追踪框衔接等待帧数）。
    - `0x00050303`（加载至 A7R3 RAM `0x643ab344`）仅差 10 字节（`+0x27, +0x2d, +0x37..0x3a, +0xad, +0xbc..0xbe`，属追踪/融合策略参数）；`0x00050304` 与 `0x00050305` 为 0 差异。

---

## 11. 白平衡（AWB / CC / IE / SACC）算法入口定位

A7R3 的自动白平衡与色彩控制（Color Control, `CC`）全部位于 `av-cam.bin`（`0x635c6000`）RTOS 侧，核心代码集中在 **`0x63ac5000..0x63af8000`** 与下游矩阵/增益输出区 **`0x63d7b000..0x63d85000`**：

| 模块 / 函数 / 任务 | `av-cam.bin` 定位地址 | 职责说明 |
| --- | --- | --- |
| `CAM_AWB` RTOS 任务 | `0x63ac5cec`（`SetAffinity_CAM_AWB`）、任务名 `0x63f5f30e` | 独立高优相机白平衡计算任务 |
| `CC miniRaw` + `OPD` + `FaceInfo` | `0x63ad899a`、`0x63f5ec2f`、`0x63f5e3e2` | 白平衡输入：缩略 Raw 网格统计（miniRaw）、OPD 光测统计、人脸肤色/位置信息 |
| `IE`（Illuminant Estimation）光源估计 | `0x63ad619a`（Get）、`0x63ad734c` / `0x63ad7590`（Set） | `[LightNum][MapNum]` 多光源置信度与色温/偏色权重图计算 |
| `CalAwbAim()` 白平衡目标增益 | `0x63ad61be`、`0x63ae5468`（字符串 `0x63f5fdf9 / 0x63f5fe16`） | 结合场景与曝光 ID 算得 `AwbRawAim`，写入 `[r3, #672/#674]`（R/B Gain，如 `0x63ae5432..0x63ae543e`） |
| `PreReview_*DevelopParam()` / `CalLpfBuf` | `0x63ac678c`、`0x63ac6884`、`0x63ac6d00` | 管理 `AimR/AimB`、`EfctR/EfctB`、`ContR/ContB` 与时间域低通滤波平滑（LV/连拍防闪烁） |
| `BolAsyncLV_Write/ReadCcInfo()` | `0x63ac69be`、`0x63ac6a4e` | 异步实时取景色彩信息（`ratioR`、`ratioB`、`area`、`class`）及闪光灯 `StrbPre` 前后比值补偿 |
| `SACC`（`Stage_SACC.cpp`） | `0x63ac52a8`（`SetSACCSaEndParam`） | ZIMA DSP 局部色彩/WB 后处理阶段 |
| `LIRO SET_WB_MODE` | 字符串 `0x63f76da6`（`SET_WB_MODE[%d: %d: %d: %d: %d]`） | 接收菜单白平衡模式、微调与色温参数下发 |

---

## 12. LA-EA5 螺丝刀 AF 支持预研（Mark，对照 A7R4 v1.10 → v1.20）

- **跨代对照结论**（A7R4 v1.10 → v1.20 解包 Diff）：`lif_app.bin`、`ldr_drv.bin`、`dfe_*.bin`、全部 57 个 `VX*_lensfile.bin` 与 `lensbin_lensproperty` 均为 **0 改动**；LA-EA5 螺丝刀马达控制完全由转接环 MCU 封装在既有 E 口协议中。实际改动集中在 `av-cam.bin`（`Camera::Lens` 识别谓词 + `Camera::LC` 5 个功能簇 / 34 处调用 `isLAEA5_ScrewdriverLens` + 1 处 `bit 4` + 4 处 `0x63d4ea08`）与 `libObj.so`（`VALUEID_LENS_AF_AREA_CENTER_ONLY_EXC_CONF_LENS_CHANGEABLE_EMOUNT = 0x3000`）。
- **A7R3 v3.10 已验证基础**（与 A7R4 v1.10 高度同构，纯 RAM 可行性约 **70~80%**）：
  - `supports_cmd`：`0x6388722c`（`cmp r0, #0x5c`，已覆盖 `Command 0x5A`，运行期表基址 `0x64659029`）。
  - `[lens_info + 0x1e8]` / `[+0x1cc]` 已在位解析：`0x6385c4b4` 与 `0x6385c4e4`（直接 `movs r0, #0x5a; bl #0x63d05cdc; ldrb.w r0, [r3, #0x1e8]`，与 A7R4 v1.10 `0x6384ebc4` / v1.20 `0x63850884` 逐行一致）。
  - `focus_actuator_type`：`0x6389228c`（`[lens_info + 0x4e] & 0x0f`，11 处调用），已有 `isLAEA_MotorLens`（`0x63d03408`）与 `isLAEA_ScrewdriverLens`（`0x63d03426`）。
  - `Camera::LC` `MarioAfcState`（10 类）与 `R1_LC_1`（如 `0x6380e71a / 0x6380ea46 / 0x6380ea6c` 间距 `0x26`，与 A7R4 v1.10 完全一致）。
  - `libObj.so` 已有 `PARAMID_LENS_AF_AREA_CENTER_ONLY` / `VALUEID_LENS_AF_AREA_CENTER_ONLY`。
- **待实机第 0 步前置验证（暂缺 LA-EA5 硬件，已 Mark）**：
  - 拿到 LA-EA5 + 螺丝刀 A 口镜头后，先拉取 A7R3 机内 `/system/lif_app.bin` 与 `/system/ldr_drv.bin` 对比 A7R4 v1.20，并实机读出 `[lens_info + 0x1e8]` 的 `bit 3 / bit 4` 与 `supports_cmd(0x5A)`，确认底层透传与供电后再分阶段在纯 RAM 中实现（「AF-S 单次 + 机械限位」→「AF-C `R1_LC_1` 收敛状态机」；其中 A7R4 镜头能力结构体 `[0x643bfd10 + 0x13]` 在纯 RAM 中改为独立内核变量 + 读者 Hook，避免撑大原厂结构体）。

---

## 13. 拓展长曝档位（`a7r3_long_exp`）与统一配置持久化（`a7r3_config`）

### 拓展长曝档位（M 档 30"~BULB 之间插入虚拟定时长曝，纯 RAM + 原生定时曝光）

- 内核控制字：`A7R3_LUT_FD_LONGEXP = 0x7E64`（`a7r3_fl4_abi.h` / `a7r3_fl4.ko`：`OFF = 0`、`BLOCK_OFF = 1`、`BLOCK_ON = 2`、`QUERY = 3`）。
- 菜单开关：拓展菜单 第 4 页第 4 项「拓展长曝档位」，`PROC_ID_EXT_LONG_EXP = 0x7f40`（`OFF / 实用 45"~300" / 1/3档 40"~120" / 整档 60"~480"`）。
- RTOS 端（`av-cam.bin`，基址 `0x635c6000`）：
  - `int_gpio_xs2_bd` 机身 `S2_OFF`（松开快门）：`0x638d1b54`，补丁点 `0x638d1b94`（2B，`0xb9bc` `cbnz r4, #0x638d1bc6` → `0xe017` `b #0x638d1bc6`，跳过向 `RelMsgReceiver` 发送 `0xd00f` `msg[9]=0`，使短按松手后原生 B 门持续保持曝光）。
  - `int_gpio_xs2_bd` 机身 `S2_ON`（按下快门）：`0x638d1bf6`，补丁点 `0x638d1c36`（2B，`0xb328` `cbz r0, #0x638d1c84` → `0xe025` `b #0x638d1c84`）。
  - 跨核收帘停止通知：计时结束或曝光中途再按快门取消时，恢复 `A7R3_LEXP_KCMD_OFF` 并经 Linux `libosal_uipc.so` 直接向 RTOS `RelMsgReceiver`（`QID = 0x00040193`）发送 12 字节原生 `0xd00f` `S2_OFF` 消息 `{ 0x05, 0x00, 0x0f, 0xd0, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00 }`（并保留 `stopCapture` 兜底），原生 2s/5s/10s 自拍定时提示音、前灯闪烁及 EXIF 实拍秒数均完整保留。
- Linux 用户态（A7R3 v3.10）：
  - `viewUnified2.so`：`DataService::read` `.got.plt` `0x008cb978`、`ACT_IconShutterSpeed` 虚表 `0x008aee30` / 刷新 `0x004a7445`、`getExposureModeActVal` `0x003a0af1`（M 档实测值 `4`）、`captureStatus` `0x003ce6e1`、`stopCapture` `0x003ce579`、`getSelfTimerStatus` `0x0028a733`、`getDriveModeActVal` `0x003c15d1`。
  - `libObj.so`：`AbstractUtilityManager::createRequestModelExecuteEvent` `.got.plt` `0x0121bb80`（实地址 `0x0082f065`，拦截 `CAM_EV_STEP_SHUTTER = 0x1200b02c` / `PARAM_ID_SHUTTER_STEP = 0x1a8`）、`ParamList::~ParamList` `0x0082d415`。
- 已知显示限制：取景器底部快门栏可原生渲染 `45"`..`480"` 虚拟档位；拨轮快调时弹出的半透明快速叠加层仍显示 `BULB`，不影响实际定时曝光、自拍定时或成片 EXIF。

### 统一 SD 卡配置持久化（`a7r3_config`）

- 菜单项：拓展菜单 第 4 页 `PROC_ID_EXT_CFG_AUTOSAVE = 0x7f3e`（「自动保存设置」）、`PROC_ID_EXT_CFG_SAVE = 0x7f3f`（「立即保存全部设置」）；`PROC_ID_EXT_MAX` 随 `PROC_ID_EXT_LONG_EXP` 抬至 `0x7f40`。
- 持久化路径：`A7R3EXT\CONFIG.CFG`（优先写入已存放 `PLUGIN.SO` / `FL4.KO` / `DUALHUD.BIN` 锚点文件的 `A7R3EXT` 存储卡，支持启动自动加载与旧版 `A7R3EXT\DCAL.CFG` 兼容迁移）。

---

## 14. Fn 菜单触摸控制与上半屏滑动后拨轮（`a7r3_menu_touch` / `a7r3_gesture`）

- **挂载目标（`viewUnified4.so`，无 RELRO、`PT_LOAD #2` `0x002801f4..0x002ab6cc` RW）**：
  - `ViewFnMenu` 虚表：`vptr = 0x00293ff8`
    - `D1_SLOT = 0x00294018`（期望 `0x00189505`）
    - `D0_SLOT = 0x0029401c`（期望 `0x00189581`）
    - `EV_SLOT = 0x002940e4`（期望 `0x0018fa75`）— 捕获并追踪活跃 `g_cur_fn_view`
    - `ACT_SLOT = 0x002940f0`（期望 `0x0019432f`）— 动作分发 `int (*)(void *self, int action_id, void *arg)`
  - 内部辅助函数（Thumb）：`checker1 = 0x0018bc27`、`unhighlight = 0x0018be09`（切格前取消旧格高亮）、`openUpperNoChange = 0x00191fa5`（置 `[self+0x360]=2` 后弹出并填充上半屏半透明选择栏，不更改参数值）、`updateArrows = 0x0018cc09`。
- **联动 `viewUnified2.so` 辅助函数（`PAS_MenuSelectBeltFn`）**：
  - `getCurrentItemMenuID = 0x00554e53`、`getCurrentItemMenuID1 = 0x00554e79`、`stopAnimation = 0x00555571`。
- **`viewFnMenu.uxc` 640×480 区域与手势规则**：
  - 下半屏 2×6 网格：`Row 0: y = 304..366`、`Row 1: y = 367..428`，6 列步距 `107 px`（空槽 `-0xe1` 跳过）；点击后执行单步原生切格并只打开上半屏半透明选择栏，不直接改动参数。
  - 上半屏滑动模拟后拨轮（`y < 304`，`[self+0x360] == 2 || 3`）：横向每拖动 `46 px`（节流 `55 ms`）注入一次后拨轮动作；常规轮播项右滑 → `0x07`、左滑 → `0x08`（自然跟手），曝光补偿 / 闪光灯补偿 / 标尺项（`item_id == 0x09 / 0x0b / 0x4f`）保持右滑 → `0x08`、左滑 → `0x07`。

---

## 15. 自定义 LUT 管线与 PP 实测曲线指纹（Phase 0–4）

- **挂钩点与双 Bank ABI v2**：见 `src/kmod/a7r3_fl4_abi.h`（`COORD_VA = 0x63d7dd12`、`GRID_VA = 0x63d80826`、`PGAMMA_VA = 0x63da8dcc`、`GAMMA_SITE_VA = 0x63db22d8 -> 0x63db7984`）；`FD_BANK` 支持 `PROBE(0)` / `OFF(1)` / `CAPS(2)`（`bit0=GAMMA_REL`, `bit1=PP_ALLOW`, `bit2=PROF_MATCH`）/ `STATUS(3)`（`bit0=pp_active`, `bits6..4=gamma_profile`, `bit7=lut_active_now`）。
- **实机采全的 A7R3 v3.10 原厂 PP0–PP10 曲线指纹表**（不依赖 PP1..PP10 槽位号，按硬件实时 `segment[9] + native` 联合识别）：

| 原厂 Gamma / 模式 | `segment[9]` | `pnat` 关键点 (`0/15/31/47/63/71/79/87/95`) | 原厂 `3×3` 基矩阵 `smat` (Q10) | 原厂 CC1 `scoef[8]` | 内核归类 `a7r3_gamma_profile` |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 创意风格 STD / PP2 Still | `2,2,4,3,4,4,3,3,4` | `15/239/413/620/821/961/1023/1023/1023` | `1141,-205,88 / -52,1229,-154 / 70,-225,1179` | `0,0,0,0,128,128,128,128` | `0 (CS_STD)` |
| PP1 Movie | `2,2,4,3,4,3,4,4,3` | `22/266/403/724/926/961/996/1023/1023` | `1322,-166,-132 / -17,1068,-27 / 33,-62,1053` | 未实采 | `1 (REC709)` |
| PP3 Pro / PP4 ITU709 | `2,2,4,3,4,3,4,4,3` | `28/273/405/720/926/961/996/1023/1023` | `1282,-203,-55 / -9,1033,0 / 132,-167,1059` | 未实采 | `1 (REC709)` |
| PP5 Cine1 (Cinema) | `3,3,4,4,3,3,4,3,3` | `20/163/236/346/689/856/924/957/957` | `1259,-205,-30 / 0,1024,0 / 46,-47,1025` | 未实采 | `2 (CINE)` |
| PP6 Cine2 (Cinema) | `3,3,4,4,3,3,4,3,3` | `18/150/217/318/633/786/848/878/878` | `1259,-205,-30 / 0,1024,0 / 46,-47,1025` | 未实采 | `2 (CINE)` |
| PP7 S-Log2 (S-Gamut) | `3,3,4,4,3,3,4,3,3` | `38/269/366/471/692/805/871/918/918` | `1024,-88,88 / 51,1024,-51 / 48,-289,1264` | `-60,-24,-60,-24,64,64,64,64` | `3 (SLOG2)` |
| PP8 S-Log3 (S-Gamut3.Cine) | `3,3,4,4,3,3,4,3,3` | `84/336/412/489/646/724/770/803/803` | `1181,-188,31 / 51,1024,-51 / 118,-356,1263` | `-60,-24,-60,-24,64,64,64,64` | `4 (SLOG3)` |
| PP9 S-Log3 (S-Gamut3) | `3,3,4,4,3,3,4,3,3` | `84/336/412/489/646/724/770/803/803` | `1060,-70,35 / 51,1024,-51 / 122,-455,1357` | `-60,-24,-60,-24,64,64,64,64`（与 PP8 同 Gamma，待复核矩阵差异） | `4 (SLOG3)` |
| PP10 HLG2 (BT.2020) | `3,4,4,3,3,3,4,3,3` | `15/77/176/267/571/716/796/850/850` | `1107,14,-97 / 57,1138,-172 / 77,-501,1448`（另测得 `1121,3,-101 / 15,1283,-274 / 49,-389,1364`） | `-98,-10,-14,-13,73,62,90,74` | `5 (HLG)` |

- **菜单与持久化**：LUT 子菜单第 1 页第 4 项「影调模式/PP叠加」（`PROC_ID_EXT_LUT_MODE = 0x7f43`，`A7R3_LUT_MODE_CLASSIC / RELATIVE / PP_OVERLAY / PP_LOG`，当前 `PROC_ID_EXT_MAX = 0x7f4b`），配置键 `"lut.mode"`；`ZPLOOK01` 条目 `flags[10:8]` 编码 `target`（`0=STD`, `1=SLOG2`, `2=SLOG3`, `3=HLG`），离线拟合与内置 Log 包生成见 `tools/cube_to_zplook.py`（产物 `prebuilt/a7r3-log-rec709.zplook`）。

---

## 16. VDF 同步渲染、音量条避让与双显 V2（`a7r3_fb` / `a7r3_audio_pos` / `a7r3_disp_state` / `a7r3_dual_hud`）

- **`0x202E0200` 像素格式（真机校色确认）**：`640×480` **`RGBA4444`**（`r=[15:12], g=[11:8], b=[7:4], a=[3:0]`，8×8 Morton Z-order，底行优先）。`A7R3_O_SYNC = 04010000`（八进制）。
- **`libObj.so`**：
  - `C_DataflowInfra_StdData_OSD::SetEntry_OsdImageSizeInfo` GOT：`0x0121a504`（VDF 扫出 `PA0` 前 1:1 触发；视频模式下 >150 ms 未触发则回退 `ioctl 0xc0048211`）。
  - `ux::wgtsys::Widget::setLocalPos`：`0x005c8fe5`（Thumb）；`getLocalPos`：`0x005c8ff3`（Thumb）。
- **`viewUnified2.so`**：
  - `ACT_AudioLevelMeter` RW vtable slot[80]：`0x008b2a90`（`a7r3_audio_pos.c`，目标 `(300.0f, 68.0f)` → `x=304..538, y=92..135`，仅 UI 线程读写）。
  - `WITH_INFO` (`0x26`) 路由槽：`0x00860434`（实地址 `0x0017a5e1`）；`HIST` (`0x2a`) 路由槽：`0x00860174`（实地址 `0x001796e9`）；`LEVEL` (`0x29`) 路由槽：`0x008602d4`（实地址 `0x0017a0b1`）。
  - `UserGetLayoutMode` 返回点：`switchLcdDisp` 选型 `0x001b1f24`、保留原值 `0x001b1f06`、Gate 1 直方图 `0x001ae78c`、Gate 2 水平仪 `0x001ae7d8`。
  - `LkmLayoutModeMngrIF::GetLayoutMode(int dev)`（**单参数 `static` 函数**，`dev` 在 `r0`）：GOT `0x008ccfd0`，实地址 `0x003e48e9`。
  - `LayoutableWidgetBase::setDispState(self, bool)`：GOT `0x008cc5fc`；在模型属性 `0x171 == 4/5` 时隐藏电池图标与 `%` 的返回点：`0x004bf7b6`、`0x004bf7d8`、`0x004bfa24`（仅 `g_dual_has_v2 && g_dual_enabled && g_real_mode == 4` 时跳过 `state == 0`）。
- **`master_camera.uxc` & `viewStlrec.uxc` 布局**：
  - `ACT_Histogram` `pos.x`：`master_camera.uxc + 0x7cd5`（2B u16：`500 → 430`）。
  - 克隆主控控件 ID：`0xd1153927`（直方图）、`0xd1163927`（水平仪），统一挂到 `0x984516c0` 根节点。
  - `viewStlrec.uxc` SHA-256 指纹：`0x26` `372bb19f...945bb`（`2367` B）、`0x29` `62e66099...9d1d7`（`2318` B）、`0x2a` `6dce97a5...0ef5b`（`2452` B）。
  - `DISP` 布局资源 ID：Photo `0x02008026..0x0200802a`；Movie `0x0203a01d / 0x0203a01f / 0x0203a027 / 0x0203a029`。




