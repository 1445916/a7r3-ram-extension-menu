# Sony α7R III (ILCE-7RM3 v3.10) 原生拓展菜单（Pure-RAM）

**简体中文** | [English](README_EN.md)

[![Target](https://img.shields.io/badge/Target-ILCE--7RM3%20v3.10-blue.svg)]()
[![Release](https://img.shields.io/github/v/release/Kevin2651486613/a7r3-ram-extension-menu?label=Release)](https://github.com/Kevin2651486613/a7r3-ram-extension-menu/releases/latest)
[![Mode](https://img.shields.io/badge/Mode-Pure--RAM%20(%2Ftmp__bt)-brightgreen.svg)]()
[![Windows](https://img.shields.io/badge/Windows-One--Click%20Auto%20Driver-0078D6.svg)]()
[![Compliance](https://img.shields.io/badge/Firmware-Zero%20Proprietary%20Assets-blue.svg)]()
[![License](https://img.shields.io/badge/License-GPL--3.0-blue.svg)](LICENSE)

> [!IMPORTANT]
> ### 操作手册（推荐先看）
> - **[完整版操作手册（详细版）](docs/OPERATION_MANUAL.md)** — 每个拓展功能在哪一页、怎么打开、每个选项是什么意思、变灰了怎么排查。
> - **[小白版操作手册](docs/OPERATION_MANUAL_BEGINNER.md)** — 只讲每个功能怎么打开、怎么用，不讲原理；第一次使用推荐先看这一份。

> [!TIP]
> ### 桌面端图形界面（Beta 测试）
> - **[Desktop UI Preview 0.1.0（Beta 测试版 / Pre-release）](https://github.com/Kevin2651486613/a7r3-ram-extension-menu/releases/tag/desktop-preview-0.1.0)** — 图形化向导客户端，**目前仍处于 Beta 测试阶段**（GitHub 首页右侧栏仅展示 `Latest` 正式版，需从此链接或 Releases 列表页进入）。

面向 **Sony α7R III（ILCE-7RM3，目标固件 v3.10）** 的纯内存（Pure-RAM）动态拓展框架与自动化工具链。通过 USB Service Mode 将纯原创自研 `.so` 注入运行中的 `im.elf` 进程内存，在相机原厂 `MENU` 顶栏原生扩展出**第 7 大类「拓展菜单」**（用户态挂钩严格仅改 `.got` 与可写虚表，可选内核/RTOS 增强 `a7r3_fl4.ko` 仅作用于运行期内存）；全程**零 Flash / NAND 写入**，相机断电重启后 100% 恢复原厂状态。

> [!CAUTION]
> **相机变砖与硬件风险免责声明（使用前必读）**：本项目通过 USB Service Mode 与运行中的相机进程直接交互。虽然架构设计严格遵循纯内存、零 Flash 写入，但**操作失误、异常断电、固件版本不匹配（非 v3.10）或未预期的内存状态仍可能导致相机永久变砖、硬件损坏、拍摄数据丢失或官方保修失效**。所有风险由使用者完全自担，作者与贡献者不承担任何责任。使用或二次开发前请完整阅读 **[DISCLAIMER.md](DISCLAIMER.md)**，并仅在 **ILCE-7RM3 固件 v3.10** 的非重要拍摄场景下测试。

> [!NOTE]
> **维护主线与零固件合规声明**：
> - **唯一持续维护主线（`main` / `feat/native-tab7-a1`）**：原生第 7 大类拓展菜单 + 纯内存菜单触摸控制，直接调用原厂 GPU 光栅化与索尼系统字库。
> - **MD3 归档路线（Tag `v1.0-md3` / [`src/legacy/`](src/legacy/)）**：**已暂停开发，仅归档保留**，不再维护，也不再接受 MD3 新功能 PR。
> - **零固件分发**：本仓库**不包含**任何 Sony 固件、专有 `.so`、布局二进制或字库数据；Windows 一键驱动助手 `wdi-simple.exe` 依据上游 LGPL-3.0 / GPL-3.0 协议独立存放在 [`tools/win_driver/`](tools/win_driver/)。

---

## 预编译内置（普通用户免装 LLVM / 免手动 Zadig / 免单独下载 `.so`）

> [!IMPORTANT]
> **普通体验用户不需要安装 LLVM，不需要手动配置 Zadig，也不需要单独下载或联网拉取 `.so`！**
> 纯原创预编译产物已直接内置在 [`prebuilt/demo_native_tab7_ram.so`](prebuilt/demo_native_tab7_ram.so)（随仓库打包）。只要电脑装有 **Python 3.10+**，下载本仓库后**直接双击 [一键注入拓展菜单.bat](一键注入拓展菜单.bat)** 即可全自动完成注入与驱动还原。

| 项目 | 内容 |
| --- | --- |
| 当前版本 | [`v3.2`](https://github.com/Kevin2651486613/a7r3-ram-extension-menu/releases/tag/v3.2)（[全部 Releases](https://github.com/Kevin2651486613/a7r3-ram-extension-menu/releases/latest)；内置产物与源码同步：**实时取景示波器（拍照 6 槽 DDR0 + 视频片上 SRAM 自动切换，无闪烁 Morton 叠加）**、**5 模式原生 640×320 回放示波器套件 + 右下角合焦清晰度评分**、**4K/1080p H.264 8-bit/伪 10-bit 4:2:2**、**录制红框提示**、**EV 拨盘屏蔽与长按按键+任意波轮替代**、**5GHz SDIO 双向聚合与高清无线图传**、**视频降噪关闭/DCV 柔和**、**机背屏 60fps 实时取景** 与 **PP7/PP8/PP10 原厂 CC1 `scoef[8]` 硬件校准**） |
| 随仓库内置 `.so` | [`prebuilt/demo_native_tab7_ram.so`](prebuilt/demo_native_tab7_ram.so)（`540,012 bytes`，纯原创零 Sony 固件字节，开箱即用且兼容固化入口 SD 自加载） |
| `.so` SHA-256 | `50847f16cca07ba52d4917abea1228aa0c2680f39b5ce9d9a421187a702207f0` |
| 随仓库内置 LUT `.ko` | [`prebuilt/a7r3_fl4.ko`](prebuilt/a7r3_fl4.ko)（`40,800 bytes`，`bbeb3689...2d08cf2`）与 [`prebuilt/a7r3_lut_probe.ko`](prebuilt/a7r3_lut_probe.ko)（`6,380 bytes`，`3346b620...c4f147`） |
| 随仓库内置 LUT 风格包 | [`prebuilt/default-18.bin`](prebuilt/default-18.bin)（`38,832 bytes`，18 组风格开箱即用，`10324993...13484f`，MIT）与 [`prebuilt/a7r3-log-rec709.zplook`](prebuilt/a7r3-log-rec709.zplook)（`18,256 bytes`，7 组 S-Log2/S-Log3/HLG 直出 Rec.709 还原包，`3a812315...3b9eaa`） |
| 独立 Release 镜像 | [`demo_native_tab7_ram.so`](https://github.com/Kevin2651486613/a7r3-ram-extension-menu/releases/latest/download/demo_native_tab7_ram.so)（仅当删空 `prebuilt/` 且无本地 `build/` 时兜底拉取） |

---

## 机内功能与菜单一览（4 主页 + 7 原生二级菜单）

注入成功后，在相机按下 `MENU` 键，顶栏右侧会出现原厂风格的**第 7 个大类「拓展菜单」**（共 4 主页，其中第 1 页包含「相册显示增强」与「曝光补偿波轮」2 个原生二级菜单、第 3 页包含 5 个原生 `PAS_MenuListCategorizedItem` 二级菜单，含 1/4 屏实时侧边浮窗与多页细调项）：

| 所在位置 | 菜单项 | 类型 | 功能说明 |
| --- | --- | --- | --- |
| 第 1 页 | **DISP同显增强** | 开关 | 默认随 V2 载荷开启：`0x29`（水平仪页）保留全信息（`M`、卡信息、常亮电池 `%`、左右竖栏/底栏）并同显数字水平仪与左移直方图（`x=430`）；`0x2a`（直方图页）同显数字水平仪与左移直方图（无图标泄漏）；`0x26`/`0x27`/`0x28`/黑底大字信息页保持原厂未动（支持 `/tmp_bt` 与 SD 卡 `A7R3EXT\DUALHUD2.BIN`，无 V2 时回退 `DUALHUD.BIN`） |
| 第 1 页 | **实时取景画幅遮罩** | 四档选择 | 在实时取景画面通过原生 `ACT_IconGridLine` GPU 合成叠加 `关闭` / `4:3` / `1:1` / `2.35:1` 构图遮罩 |
| 第 1 页 | **遮罩显示样式** | 三档选择 | 设置实时取景画幅遮罩的显示风格：`半透明` / `纯黑` / `仅框线` |
| 第 1 页 | **相册显示增强** | 原生二级菜单 | 进入二级菜单设置相册回放显示增强，含下面两项；两项均已接入 `A7R3EXT\CONFIG.CFG`（键 `pb_focus` / `pb_wave`），「重置全部」会一并关闭 |
| 第 1 页 › 相册显示增强 | **相册显示焦点位置** | 三模式选择 | 回放照片时自动解析 EXIF Sony MakerNote (`0x2027`) 并叠绘像素级无损对焦框（`关闭` / `小` / `大`）；兼容连拍组、`DISP`、放大与 `MENU` 退让 |
| 第 1 页 › 相册显示增强 | **相册示波器** | 五档选择：`关闭` / `亮度波形` / `RGB 分量图` / `波形 + 矢量图` / `伪色曝光图`；挂载在回放 `无UI` 页之后的独立第 4 个 `DISP` 档位（无原生文字遮挡）。小窗默认 `256×128` 停靠左下角，单击循环切换类型、双击切换至原生 1:1 **`640×320`** 横向铺满放大模式（伪色为 `320×240 ×2` 精准对齐照片），再次双击退出（放大时自动隐藏焦点框）；含 `41%/70%` IRE 与 `H/L/P` 裁切统计，并在屏幕右下角独立停靠合焦清晰度评分条 `Sxx` |
| 第 1 页 | **菜单触摸控制** | 开关 | 为原生按键式界面注入纯内存触摸控制：支持 7 大类直达、标题栏翻页、行项点击、**一级/二级菜单弹窗点选自动切换并关闭**、**屏幕右下角触摸返回**、白平衡滚轮点选、**取景界面底部上滑唤出 Fn、下滑关闭 Fn**、**Fn 菜单 2×6 触摸点选（仅唤出上半屏半透明选择栏而不直接改动参数）与上半屏左右滑动连续模拟后拨轮（常规轮播项自然拖拽，曝光/闪光补偿保持直觉方向）**，以及相册滑动翻页与双指缩放 |
| 第 1 页 | **曝光补偿波轮** | 原生二级菜单 | 进入二级菜单管理物理曝光拨盘屏蔽与按键+波轮替代调节，含下面两项；均已接入 `A7R3EXT\CONFIG.CFG`（键 `ev_shield` / `ev_hold_key`）与「重置全部」 |
| 第 1 页 › 曝光补偿波轮 | **屏蔽物理曝光波轮** | 开关 | 拦截物理 EV 曝光补偿拨盘事件与轮询状态，防止误触改变曝光 |
| 第 1 页 › 曝光补偿波轮 | **长按按键调曝光补偿** | 九档选择 | `关闭` / `Fn` / `MENU` / `C1` / `C2` / `C3` / `C4` / `AEL` / `录像键`（仅开启「屏蔽物理曝光波轮」后可用，与浮窗快捷键自动互斥）；按住期间转动前拨轮、后拨轮或屏幕侧转盘按 `0.3/0.5 EV` 步进调曝光补偿，松开即刻恢复波轮原功能，短按透传原有按键功能 |
| 第 2 页 | **原生 4:3 画幅** | 开关 | 纯内存解锁原生 4:3 画幅及 JPEG 尺寸（基于 `a7r3_fl4.ko` 与用户态节点切换，断电恢复） |
| 第 2 页 | **B门 14-bit RAW** | 开关 | 纯内存解锁 B 门 14-bit RAW 采集（开启长曝降噪时自动回落 12-bit） |
| 第 2 页 | **5Ghz WiFi** | 六档选择 | 免重启免写盘切换 5GHz Wi-Fi 热点及信道（`关闭` / `自动` / `信道 36` / `信道 44` / `信道 149` / `信道 161`），同步挂载 SDIO TXGLOM/RXCHAIN 双向聚合加速与 `1024×680@30fps` 高清无线图传（修改后重开传输生效） |
| 第 2 页 | **扩展长曝档位** | 四档选择 | 在 M 档 `30"` 与 `BULB` 之间插入虚拟定时长曝（`关闭 / 实用 45"~300" / 1/3档 40"~120" / 整档 60"~480"`），物理快门短按即可单张定时曝光并按时自动收帘（再按提前结束），完整保留原生 `2s/5s/10s` 自拍定时提示音与红灯倒计时 |
| 第 2 页 | **UI 60fps 加速** | 开关 | 纯 GOT 原子替换解除菜单 30fps 锁定，并缩短过场动画帧数与按键连发延迟，提升界面与列表滚动跟手度 |
| 第 2 页 | **机背屏 60fps 取景** | 开关 | 在「显示质量=高」时纯内存解锁机背 LCD 60fps 实时取景（EVF 仍保持高质量，键 `rear_lcd60`） |
| 第 3 页 | **自定义 LUT 设置** | 原生 3 页二级菜单 | 第 1 页选择 LUT 风格（支持 `ZPLOOK01` `.zplook` 最多 64 组与 `ZVLOOK01` `.bin`，含 PP/Log 自动匹配/旁路）、切换 SD 卡 `/LUT/`/`/ZVC/` 或内置风格包（最多 16 包）、热扫描刷新 SD 卡包、设置 **「影调模式/PP叠加」**（`经典 / 相对 / 叠加常规PP / 全PP+Log直出`）并可一键唤出 **1/4 屏纯色侧边实时 LUT 浮窗**；第 2 页调节 `强度`（`10%`～`200%`）、`对比度`/`饱和度`/`高光`/`阴影`（`-6`～`+6`）与 `褪色`（`0`～`9`）；第 3 页配置浮窗长按快捷键（`关闭 / Fn / MENU / C1 / C2 / C3 / C4`）、左右停靠与半按快门退出 |
| 第 3 页 | **快门音效设置** | 原生二级菜单 | 进入二级菜单配置 `快门自定义音效`（`关闭` / `机械` / `电子` / `均启用`）、`选择快门音效`、`快门音效音量`（`低`/`中`/`高`）、`试听当前快门音效` 与 `刷新SD卡音效列表` |
| 第 3 页 | **包围对焦设置** | 原生二级菜单 | 设置拍摄张数（`5~21` 的奇数：5/7/9/11/13/15/17/19/21）、对焦步幅（`1~10 步`）、方向（`近→远 / 远→近 / 围绕焦点`）、照片以组显示与拍完回原点；「围绕焦点」下按快门仅作触发，会先移动到最近端起点再拍摄，结束后回到中心焦点；第 2 页可设拍摄时状态常驻、浮窗快捷键（关/Fn/MENU/C1~C4，长按 0.45s 打开/关闭浮窗）并打开包围对焦侧栏浮窗（仅 开始/停止、张数、步幅、方向 4 行；开始拍摄后自动缩为 `已完成/总张数` 计数小窗） |
| 第 3 页 | **视频增强设置** | 原生 2 页二级菜单 | 第 1 页在原生「记录设置」追加高码率（`150M`/`200M`/`250M`）、`1080p` 超采策略（全幅 `4K` / S35 `5.2K`）、短 GOP 间隔与实验性 `H.265`（支持 `4K 30p/25p 60M` 与 `1080p 60p/50p 50M` 编码封装，需电脑播放；**如需在机内相册看到 H.265 录像文件，需同时开启「代理录制（PX）」**）；第 2 页提供 **录影降噪控制**（关闭视频时域/空间降噪）、**DCV 柔和去马赛克**（挂载减半 `/usr/sabin` 锐化表，重进摄像模式生效）、**录制红框提示**（录像期间在屏幕外圈 GPU 叠加 8 px 半透明红框，支持与画幅遮罩同时显示、按停录即刻清除）与 **色度与位深**（`4K` 与 `1080p`（含超采 `1080p`）均支持 `H.264 4:2:2 8-bit` 与 `4:2:2 10-bit(伪)`，切换后需切一次模式或分辨率重建编码通道生效） |
| 第 3 页 | **机背屏幕校色** | 原生 3 页二级菜单 | 基于 VPH 输出端 3×3 CCM 的仅机背 LCD 校色（EVF 自动跳过）：含 **1/4 屏实时校色浮窗**（`Fn` 一键对比原厂、左右停靠、半按快门退出、`Fn/MENU/C1~C4` 长按快捷键）、6 档预设（含 `手动自定义`）、7 轴手动微调（`色温 / 色调 / 饱和度 / 色相 / 红绿蓝增益` `-10..+10`），已接入统一 SD 卡配置持久化 `A7R3EXT\CONFIG.CFG`（兼容迁移旧版 `DCAL.CFG`） |
| 第 3 页 | **STAPLE 追踪增强** | 开关 | 纯 RAM 将拍照与视频模式锁定 AF 追焦引擎由原厂 BT 替换为 STAPLE 追踪增强（含 `.text` 补丁抗休眠恢复与视频 `StapleWork` 槽位修复） |
| 第 4 页 | **实时取景示波器** | 五档选择 | 在实时取景界面左下角经 `SetEntry_OsdImageSizeInfo` VDF 1:1 同步零闪烁叠加（`关闭` / `亮度波形` / `RGB 分量图` / `矢量示波器` / `伪色曝光图`）：拍照读取 640 宽 full-res DDR0 缓存（`0x00030700`），视频自动切至片上 SRAM（`0x80203264`）并自动上移 `CH1`/`CH2` 音量条避让；有左栏页（`0x26`/V2 `0x29`/视频）自动右移 `ox=68`，无左栏页（`0x27`/`0x28`/`0x2a`）贴左 `ox=4`，黑底大字信息页（`mode 6`）自动隐藏，已接入 `A7R3EXT\CONFIG.CFG`（键 `lv_wave`） |
| 第 4 页 | **自动保存设置到卡** | 开关 | 修改拓展菜单任意参数约 `1.5 s` 后自动写入 SD 卡 `A7R3EXT\CONFIG.CFG`（开机注入后自动读取还原） |
| 第 4 页 | **立即保存全部设置** | 执行 | 立刻将拓展菜单全部当前设置保存至 SD 卡 `A7R3EXT\CONFIG.CFG` |
| 第 4 页 | **恢复全部默认设置** | 执行 | 一键将拓展菜单内所有增强开关、遮罩、5GHz Wi-Fi、LUT 与浮窗快捷键、包围对焦、视频、屏幕校色、扩展长曝与 STAPLE 追焦恢复为默认状态 |

### 模块与源码对应关系

- 入口与线程管理：[`src/entries/demo_native_tab7.c`](src/entries/demo_native_tab7.c)（含双模初始化与加载成功 `"EXT LOADED"` Toast 提示）
- 原生第 7 大类与设置节点树：[`src/modules/a7r3_native_tab7.c`](src/modules/a7r3_native_tab7.c)
- 自定义 LUT 管理与 `ZPLOOK01`/`.bin` SD 卡多包热加载：[`src/modules/a7r3_lut.c`](src/modules/a7r3_lut.c) / [`src/modules/a7r3_lut.h`](src/modules/a7r3_lut.h) / 离线批量 `.cube` 转换打包 [`tools/cube_to_zplook.py`](tools/cube_to_zplook.py)
- 1/4 屏实时 LUT 侧边浮窗与快捷键唤出：[`src/modules/a7r3_lut_view.c`](src/modules/a7r3_lut_view.c) / [`src/modules/a7r3_lut_view.h`](src/modules/a7r3_lut_view.h) / [`tools/gen_lut_view_font.py`](tools/gen_lut_view_font.py)
- 机背 LCD 校色（预设 + 7 轴手动 CCM + 实时浮窗）：[`src/modules/a7r3_display_cal.c`](src/modules/a7r3_display_cal.c) / [`src/modules/a7r3_display_cal.h`](src/modules/a7r3_display_cal.h) / [`tools/gen_dcal_font.py`](tools/gen_dcal_font.py)
- 扩展长曝档位（M 档 >30" 虚拟定时长曝与跨核 UIPC 收帘）：[`src/modules/a7r3_long_exp.c`](src/modules/a7r3_long_exp.c) / [`src/modules/a7r3_long_exp.h`](src/modules/a7r3_long_exp.h)
- STAPLE 追踪增强（拍照与视频锁定 AF 引擎切换）：[`src/modules/a7r3_staple_track.c`](src/modules/a7r3_staple_track.c) / [`src/modules/a7r3_staple_track.h`](src/modules/a7r3_staple_track.h)
- 统一 SD 卡配置持久化（`A7R3EXT\CONFIG.CFG`，含自动防抖保存与 `DCAL.CFG` 迁移）：[`src/modules/a7r3_config.c`](src/modules/a7r3_config.c) / [`src/modules/a7r3_config.h`](src/modules/a7r3_config.h)
- 包围对焦与连拍组管理：[`src/modules/a7r3_focus_bracket.c`](src/modules/a7r3_focus_bracket.c) / [`src/modules/a7r3_focus_bracket.h`](src/modules/a7r3_focus_bracket.h)
- 视频高码率 / 1080p 超采 / H.265 实验性封装：[`src/modules/a7r3_video_mod.c`](src/modules/a7r3_video_mod.c) / [`src/modules/a7r3_hevc_mux.c`](src/modules/a7r3_hevc_mux.c)
- UI 60fps 与滚动动画加速：[`src/modules/a7r3_perf_fix.c`](src/modules/a7r3_perf_fix.c) / [`src/modules/a7r3_perf_fix.h`](src/modules/a7r3_perf_fix.h)
- SD 卡内核模块自加载（兼容固化入口）：[`src/modules/a7r3_kmod.c`](src/modules/a7r3_kmod.c) / [`src/modules/a7r3_kmod.h`](src/modules/a7r3_kmod.h)
- 纯 RAM 4 管线 LUT / B门14bit / 原生4:3 / 视频编码 / STAPLE 追踪 / 拓展长曝 `S2` 拦截内核模块与只读探针：[`src/kmod/`](src/kmod/)（双 Bank Ping-Pong ABI v2，构建脚本 [`tools/build_lut_kmod.py`](tools/build_lut_kmod.py)）
- B 门 14-bit RAW、原生 4:3 画幅、纯内存 5GHz Wi-Fi 热点：[`a7r3_bulb14.c`](src/modules/a7r3_bulb14.c)、[`a7r3_aspect43.c`](src/modules/a7r3_aspect43.c)、[`a7r3_wifi5g.c`](src/modules/a7r3_wifi5g.c)
- 纯内存菜单触摸控制：[`src/modules/a7r3_menu_touch.c`](src/modules/a7r3_menu_touch.c)（支持 `state=1/5/6`、二级菜单弹窗、白平衡滚轮、Fn 菜单网格点选与右下角触摸返回）
- 触控手势与 Fn 上半屏滑动后拨轮：[`src/modules/a7r3_gesture.c`](src/modules/a7r3_gesture.c)
- 实时取景画幅遮罩（GPU 合成）与录制红框提示：[`src/modules/a7r3_frame_mask.c`](src/modules/a7r3_frame_mask.c)
- **DISP同显增强 / 双显 V2**：[`src/modules/a7r3_dual_hud.c`](src/modules/a7r3_dual_hud.c) + [`src/modules/a7r3_disp_state.c`](src/modules/a7r3_disp_state.c) —— 运行时优先加载 `/tmp_bt/dual_hud_v2_payload.bin`（SD 回退 `A7R3EXT\DUALHUD2.BIN`，`DHU2` 魔数 + `2491/2514` 长度 + FNV-1a-32 校验），无 V2 时自动回退旧版 `dual_hud_payload.bin`（`DUALHUD.BIN`）；独占 `libObj.so` `getResID` GOT（`0x0121a5c0`）转发 `DISP` 状态并懒加载执行 `master_camera.uxc + 0x7cd5`（直方图 `x: 500 → 430`）COW 偏移；**编译出的 `.so` 本身含零字节 Sony 布局数据**
- 视频音量条多实例避让：[`src/modules/a7r3_audio_pos.c`](src/modules/a7r3_audio_pos.c) / [`src/modules/a7r3_audio_pos.h`](src/modules/a7r3_audio_pos.h)（仅 UI 线程将 `ACT_AudioLevelMeter` 移至 `(300, 68)`，退出/关闭还原）
- 回放对焦点显示：[`src/modules/a7r3_pb_focus.c`](src/modules/a7r3_pb_focus.c)
- 回放 5 模式示波器套件与清晰度评分（独立 `DISP` 页、读取回放缓冲环、原生 `640×320` + 独立右下角角标叠加层、触控单击/双击交互，细节见 [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) 第 7.1 节）：[`src/modules/a7r3_pb_wave.c`](src/modules/a7r3_pb_wave.c) / [`src/modules/a7r3_pb_wave.h`](src/modules/a7r3_pb_wave.h)
- 实时取景 5 模式示波器（拍照 DDR0 6 槽 `0x00030700` + 视频片上 SRAM `0x80203264` 自动切换与无闪烁 Morton 叠加）：[`src/modules/a7r3_lv_wave.c`](src/modules/a7r3_lv_wave.c) / [`src/modules/a7r3_lv_wave.h`](src/modules/a7r3_lv_wave.h)
- 电子快门自定义音效与 SD 卡读写通道：[`src/modules/a7r3_shutter_sfx.c`](src/modules/a7r3_shutter_sfx.c)
- 底层系统调用、显存采样、Toast/侧边浮窗合成、绘制与输入钩子：[`src/core/`](src/core/)
- 曝光补偿波轮屏蔽与长按按键+任意波轮调 EV：[`src/modules/a7r3_ev_dial.c`](src/modules/a7r3_ev_dial.c) / [`src/modules/a7r3_ev_dial.h`](src/modules/a7r3_ev_dial.h)
- 机背 LCD 60fps 实时取景解锁：[`src/modules/a7r3_rear_lcd60.c`](src/modules/a7r3_rear_lcd60.c) / [`src/modules/a7r3_rear_lcd60.h`](src/modules/a7r3_rear_lcd60.h)

---

## 快速开始

### 方式一：普通体验用户（Windows 全自动一键注入 — 免装 LLVM、免手动 Zadig，已真机验证）

> [!TIP]
> 仓库已随包内置最小 MIT `pmca` 通信层（[`tools/vendor/pmca/`](tools/vendor/pmca)）与纯原创预编译插件（[`prebuilt/demo_native_tab7_ram.so`](prebuilt/demo_native_tab7_ram.so)），且运行时双显载荷 `/tmp_bt/dual_hud_payload.bin` 与插件完全解耦。普通体验用户**无需安装 LLVM 编译器**、**无需克隆外部仓库**、**无需手动跑 Zadig**、**无需单独下载 `.so`**，双击一键脚本即可完成全部流程。

1. **安装 Python 3.10+（仅首次需要）**：
   - **Windows 一键命令行安装**（Win10 / Win11 打开 PowerShell 运行，装完后重新打开终端或直接双击 `.bat` 刷新环境变量）：
     ```powershell
     winget install Python.Python.3.12
     ```
   - **官方安装包下载**：[Python for Windows 官方下载页](https://www.python.org/downloads/windows/)（其他系统见 [python.org/downloads](https://www.python.org/downloads/)；Windows 安装界面底部务必勾选 **`Add python.exe to PATH`**）。
   - *（Python 依赖会由下一步的双击脚本自动补装，如需提前手动安装也可运行 `pip install -r requirements.txt`。）*
2. **设置相机并连线**：
   - 将相机 `MENU -> 设置(黄箱子) -> USB连接` 设为 **大容量存储 (Mass Storage)**，通过数据线直连电脑并开机。
3. **双击一键注入（全自动闭环）**：
   - 直接双击根目录 **[一键注入拓展菜单.bat](一键注入拓展菜单.bat)**（或以管理员运行 `python tools/a7r3_addon_console.py one-click`）。
   - 脚本会自动完成全部闭环并已在真实 Windows 环境验证通过：
     1. 自动请求 UAC 管理员权限，并检测补装缺失的 3 个 Python 依赖（`keystone-engine`、`pyusb`、`pycryptodomex`）；
     2. 自动校验并选用仓库内置 [`prebuilt/demo_native_tab7_ram.so`](prebuilt/demo_native_tab7_ram.so)、[`prebuilt/a7r3_fl4.ko`](prebuilt/a7r3_fl4.ko) 与 [`prebuilt/default-18.bin`](prebuilt/default-18.bin)（本地 `build/` 存在时优先使用本地编译版；附加 `--no-lut` 可跳过 LUT 内核模块）；
     3. 自动将内置驱动助手复制到临时目录（规避下载目录 / 工作区的 Low Mandatory Level 与 Mark-of-the-Web 限制），临时为 `054C:0BFF` 安装 `libusb-win32`；
     4. 自动切入 Service Mode 并临时绑定 `054C:0336` / `02A9`；
     5. 如本机尚无运行时双显载荷，自动从已连接相机只读提取 `viewStlrec.uxc`、校验 SHA-256 后生成并上传 `/tmp_bt/dual_hud_payload.bin`；
     6. 纯 RAM 注入 `demo_native_tab7_ram.so` 到 `im.elf` 并校验 10 项原生钩子全部 `[OK]`；
     7. **结束后自动卸载全部临时 `libusb-win32` 驱动包并通过 `pnputil` 扫描还原 Windows 原生 `USBSTOR`**。
   - 看到注入完成且原生驱动已恢复后即可安全拔线，在相机上按 `MENU` 体验第 7 大类「拓展菜单」。

---

### 方式二：开发者 / 从源码编译（Windows / macOS / Linux）

1. **准备 Python 环境**：同方式一第 1 步（无需单独克隆 `Sony-PMCA-RE`）。
2. **安装 LLVM 交叉编译工具链**（需包含 `clang`、`ld.lld`、`llvm-readelf`，版本 ≥ 16）：
   - **Windows**：一行命令安装，构建脚本会自动探测 `C:\Program Files\LLVM\bin`（无需再手动配置 `.env.local`）：
     ```powershell
     winget install LLVM.LLVM
     ```
   - **macOS**：`brew install llvm libusb`（注意勿使用缺 `ld.lld` 的 Xcode 自带 `/usr/bin/clang`；macOS 仅完成工具链适配，作者尚未在真机 Mac 上实测 USB 注入）。
   - **Linux (Ubuntu/Debian)**：`sudo apt install clang lld llvm libusb-1.0-0`（需配置 Sony `054c` `udev` 规则或用 `sudo` 运行；Linux 同样未在真机外围完成批量用户回归）。
3. **编译并部署**：
   - **Windows 一键重新编译 + 注入 + 还原驱动**：
     ```powershell
     .\一键注入拓展菜单.bat --rebuild
     ```
     *(若本地尚无 `firmware/lib/`，脚本会自动从已连接相机只读提取 `libc-2.11.2.so`、`libdl-2.11.2.so`、`libpthread-2.11.2.so` 到被 `.gitignore` 忽略的 `firmware/lib/` 目录。)*
   - **常用 CLI 子命令**（可运行 `python tools/a7r3_addon_console.py <命令>` 或双击 **[启动拓展菜单工具.bat](启动拓展菜单工具.bat)** 打开交互菜单）：

     | 命令 | 作用 |
     | --- | --- |
     | `one-click` | 缺包自动 `pip` → 优先用 `build/` 或内置 `prebuilt/.so` → 自动换驱 → 注入 → 全量还原驱动 |
     | `one-click --rebuild` | 强制从源码重新编译 `.so` 并完成全自动注入与驱动还原 |
     | `download-so` | 手动从 GitHub Releases 拉取最新版预编译 `demo_native_tab7_ram.so` 并校验 SHA-256 |
     | `init-camera` | 连机从相机只读拉取 `/lib` 三件套（MD5 校验）与运行时双显载荷 `.bin` |
     | `check` | 离线检查 Python 依赖、工具链、驱动助手状态、运行时载荷与 `.so` ELF 边界 |
     | `build` | 单独交叉编译生成 `build/demo_native_tab7_ram.so` |
     | `deploy` | 将当前 `build/demo_native_tab7_ram.so`（及双显载荷）部署进相机内存 |
     | `update` | 编译 + 部署（不自动换驱，适合已手动配置好 libusb 的开发者） |
     | `status` | 查询在线 `im.elf` PID、`/tmp_bt/addon.log` 挂钩摘要与最近日志 |
     | `lut-stat` | 查询机内 LUT 内核态命中计数、PP 曲线分类与实时旁路状态 |
     | `quit` | 不重启相机安全卸载全部钩子并退出插件线程 |
     | `restore-driver` | Windows 手动卸载全部 Sony 临时 `libusb-win32` 驱动包并恢复 `USBSTOR` |
     | `gen-payload --from-camera` | 单独从已连接相机或本地固件生成 `build/dual_hud_payload.bin` |

---

### 方式三：手机（Android + Termux，免 root）

没有电脑时，可以用一台 Android 手机通过 OTG 线完成同样的纯 RAM 注入。
完整文档见 [`mobile/README.md`](mobile/README.md)。

**前提**：Termux（F-Droid 版）+ **Termux:API** 应用 + OTG 数据线；
相机 `MENU -> 设置(黄箱子) -> USB连接` 设为 **大容量存储 (Mass Storage)**。

```bash
pkg install -y git
git clone https://github.com/Kevin2651486613/a7r3-ram-extension-menu
cd a7r3-ram-extension-menu
bash mobile/install.sh      # 装依赖 + 汇编器自检 + 注册 inject 命令
inject                      # 插上相机后，一条命令完成注入
```

它会自动扫描设备、切 Service Mode、等待 `054C:0336` 重枚举，再部署插件；
免 root，全程零 Flash 写入。若相机已在服务模式会跳过切换直接部署，
所以中途失败后重跑一次 `inject` 即可续跑。

> 原生 keystone 在 aarch64 的 Termux 上没有可用轮子，
> [`mobile/termux/keystone.py`](mobile/termux/keystone.py) 把同一接口转发给 Termux 自带的
> `llvm-mc` + `ld.lld` + `llvm-objcopy`，输出与真 keystone 逐字节一致
> （`mobile/termux/selftest.py` 可验证）。

> 已知限制：每次开机都要重新注入；首次会弹 USB 授权框；
> 免 root 依赖机型允许内核 detach，部分机型会报 `BUSY`，此时只能改用电脑或 root。

---

## 安全边界与 Fail-Closed 设计

1. **零 Flash / NAND 写入**：所有部署文件和运行时日志严格限制在 `/tmp_bt/`；部署前强制验证 `/tmp_bt` 为 `tmpfs` 挂载点且剩余空间充足，断电重启即彻底清空。
2. **用户态零 `.text` 代码段补丁（运行期纯 RAM 增强）**：用户态插件绝不改写固件只读代码页，全部功能钩子均通过原子替换 `.got` 表槽位，或复制可写 C++ 虚表并切换实例 `vptr` 实现；可选的纯 RAM 内核/RTOS 增强（`a7r3_fl4.ko`、`14-bit BULB`、原生 `4:3`、`STAPLE` 抗休眠恢复等）仅驻留运行期内存，绝不刷写 Flash 分区。
3. **多重 Fail-Closed 校验**：
   - [`deploy_ram.py`](tools/deploy_ram.py)：严格校验 `ELF32 ARM ET_DYN` 格式、`/tmp_bt/` 白名单路径、`pidof im.elf` 唯一性、核心动态库映射、`31` 槽位上限与远程 `mmap2` 地址范围；相机型号校验非 `ILCE-7RM3` 或无法读取时直接中止（不默认绕过）。
   - [`gen_dual_hud_payload.py`](tools/gen_dual_hud_payload.py) & [`a7r3_dual_hud.c`](src/modules/a7r3_dual_hud.c)：构建载荷时强制对源 `viewStlrec.uxc` 记录执行 SHA-256 指纹校验；机内读取 `/tmp_bt/dual_hud_payload.bin` 时再次校验 `"DHUD"` 魔数、`2380` 长度与 FNV-1a-32 校验和。
   - **禁止 `dlclose()` 强卸**：卸载流程先还原 `.got` / `vptr` 并通知工作线程安全退出，避免仍在函数内的系统线程退栈崩溃。
4. **Windows 自动驱动回滚**：即使安装或注入阶段中断，再次运行 `一键注入拓展菜单.bat` 或 `python tools/a7r3_addon_console.py restore-driver` 均可清除全部 Sony 临时 `libusb-win32` INF 包并还原原生 `USBSTOR`。

---

## SD 卡自定义快门音效（可选）

在相机存储卡根目录创建 `/SHUTTER_SFX/` 文件夹，放入**未压缩 PCM `.wav`** 音频（推荐 `24 kHz`、单声道、`16-bit PCM`，时长建议 `<= 0.65 s`），即可在菜单第 3 页「快门音效设置」二级菜单中选择并试听：

```powershell
ffmpeg -i input.mp3 -c:a pcm_s16le -ar 24000 -ac 1 shutter_custom.wav
```

---

## 纯 RAM 自定义 LUT（内置风格 + 一键 `.cube` 转包）

双击 [`一键注入拓展菜单.bat`](一键注入拓展菜单.bat) 或运行 `python tools/a7r3_addon_console.py one-click` 时，现已**默认自动部署** `a7r3_fl4.ko` 与内置 18 组风格包 [`prebuilt/default-18.bin`](prebuilt/default-18.bin)（同时 `sd_card/` 默认附带 [`prebuilt/a7r3-log-rec709.zplook`](prebuilt/a7r3-log-rec709.zplook) Log/HLG 直出还原包），同步作用于实时取景、EVF 与直出 JPEG，**不改动任何 Flash 分区**：

1. **三步无脑转换你自己的 `.cube` 文件（离线批量拟合）**：
   1. **丢入目录**：把 `.cube` 3D LUT 文件放进根目录 [`lut_cubes/`](lut_cubes/)（最多 64 个打进同一包）：
      - **自动识别输入源**：文件名包含 `slog3` / `sl3` → S-Log3，`slog2` / `sl2` → S-Log2，`hlg` → HLG，其余 → 创意风格（`std`）；也可建 `lut_cubes/slog3/`、`lut_cubes/slog2/`、`lut_cubes/hlg/`、`lut_cubes/std/` 子目录按目录归类（子目录优先级高于文件名）。
   2. **一键打包**：Windows 直接双击 **[打包自定义LUT.bat](打包自定义LUT.bat)**（缺 `numpy` 会自动安装），或命令行执行：
      ```powershell
      python tools/cube_to_zplook.py
      ```
      默认会输出到 **`build/custom-cubes.zplook`**；如果本地存在 `sd_card/LUT/`，还会自动同步一份到 **`sd_card/LUT/custom-cubes.zplook`**。
   3. **拷卡生效**：将生成的 `custom-cubes.zplook` 放到相机存储卡 **`/LUT/`** 目录（也可直接运行 `python tools/export_sd_pack.py --clean` 一并打包到 `sd_card/`），在相机菜单第 3 页「自定义 LUT 设置」二级菜单第 1 页点 **「刷新SD卡LUT包」** 并 **「切换 LUT 包」** 即可（若是 S-Log/HLG 包，在同一页「影调模式/PP叠加」选 **「全PP+Log直出」**）。
2. **只读探针预检（可选，确认点位匹配）**：
   ```powershell
   python tools/deploy_ram.py probe-lut
   ```
3. **CLI 自定义包或仅纯用户态模式**：
   - 使用指定 `ZVLOOK01` `.bin` 包：`python tools/a7r3_addon_console.py one-click --lut-bundle <path/to/bundle.bin>`（也可将 `.zplook` / `.bin` 放入相机存储卡 `/LUT/` 或 `/ZVC/` 目录，并在菜单第 3 页「自定义 LUT 设置」二级菜单第 1 页点 **刷新SD卡LUT包** 热加载，支持 FAT32 与 exFAT）。
   - 跳过 LUT 内核模块（仅部署纯用户态插件，可通过 `quit` 无重启完整卸载）：`python tools/a7r3_addon_console.py one-click --no-lut`。
4. **查询机内内核态命中与校准状态**：
   ```powershell
   python tools/a7r3_addon_console.py lut-stat
   ```
   - **影调模式与 PP/Log 匹配**：支持在第 3 页「LUT 参数与浮窗」内切换 `经典(仅创意)` / `相对(保DRO)` / `叠加常规PP` / `全PP+Log直出`，按曲线指纹实时区分创意风格、Cine1/2、Rec.709、S-Log2、S-Log3 与 HLG2，默认对未知或未适配的 Log/HLG 曲线自动旁路保护，并在侧边浮窗右上角实时显示当前曲线状态徽标（`CS` / `709` / `CINE` / `SL2` / `SL3` / `HLG`，旁路时带 `!`）。
   - **断电清除边界**：`a7r3_fl4.ko` 为避免 `rmmod` 瞬间图像线程滞留跳板而标记为 `[permanent]`；菜单切回「关闭」可即时直通原厂，彻底清除该内核模块需完全断电冷重启（关机后拔电池）。

---

## 固化入口 SD 卡部署（可选）

除 USB 注入外，同一份 `demo_native_tab7_ram.so` 还支持固化入口 SD 自加载（由你**开机后手动触发注入**，不会开机自动执行）。运行以下命令生成拷卡目录 `sd_card/`（已 gitignore），并拷贝到存储卡根目录：

```powershell
python tools/build_lut_kmod.py
python tools/build_addon.py
python tools/export_sd_pack.py --clean
```

| 卡上路径 | 说明 |
| --- | --- |
| `A7R3EXT/PLUGIN.SO` | 主插件 |
| `A7R3EXT/FL4.KO` / `A7R3EXT/LUT_PRB.KO` | LUT / B门 / 4:3 / 视频 / STAPLE 追焦 / 拓展长曝控制内核模块与只读探针（探针校验通过才加载） |
| `A7R3EXT/DUALHUD.BIN` / `A7R3EXT/DUALHUD2.BIN` | 双显运行时载荷（V2 全信息同显 + V1 旧版回退） |
| `LUT/default-18.bin` | 默认 18 组 LUT 风格包 |
| `LUT/a7r3-log-rec709.zplook` | 内置 7 组 S-Log2 / S-Log3 / HLG 直出 Rec.709 / 胶片还原包 |
| `LUT/custom-cubes.zplook` | （若本地已生成 `build/custom-cubes.zplook`）用户批量转换的自定义 `.cube` LUT 包 |
| `A7R3EXT/CONFIG.CFG` | （运行后生成）拓展菜单统一保存的全部设置（兼容迁移旧版 `DCAL.CFG`） |

---

## 仓库目录结构

```text
a7r3-ram-extension-menu/
├── README.md                          # 项目主页与使用指南（中文，默认，本文件）
├── README_EN.md                       # Project homepage & user guide (English)
├── DISCLAIMER.md                      # 相机变砖免责声明、稳定性警告与合规声明（必读）
├── CONTRIBUTING.md                    # 二次开发、Issue 与 PR 规范（含安全红线）
├── CREDITS.md                         # 引用工程、外部依赖与协议完整清单
├── LICENSE                            # GPLv3 开源协议与第三方随附工具说明
├── requirements.txt                   # Python 依赖清单
├── .env.example                       # 可选本机路径覆盖模板（按需复制为 .env.local）
├── .gitignore                         # 忽略 build/、.env.local、*.local.h、firmware/、experiments/ 等
├── .github/                           # Issue 表单模板与 PR 模板
├── 一键注入拓展菜单.bat                # Windows 一键全自动闭环入口（自动 UAC / 换驱 / 注入 / 还原，CRLF）
├── 启动拓展菜单工具.bat                # Windows 交互式控制台入口（CRLF）
├── 打包自定义LUT.bat                  # Windows 一键将 lut_cubes/ 下的 .cube 转为 custom-cubes.zplook（CRLF）
├── lut_cubes/                         # 放置用户自己的 .cube LUT（按 std/slog2/slog3/hlg 子目录或文件名自动识别；内容 gitignore）
├── prebuilt/                          # 随仓库内置纯原创预编译 .so / .ko / default-18.bin / a7r3-log-rec709.zplook（开箱即用，零专有固件字节）
├── sd_card/                           # （gitignore，由 export_sd_pack.py 生成）固化入口拷卡目录 A7R3EXT/ + LUT/
├── src/
│   ├── core/                          # 核心 SDK：系统调用、显存读取、绘制、输入与按键钩子
│   ├── modules/                       # 功能模块：第 7 大类、LUT 与实时浮窗、屏幕校色、扩展长曝、STAPLE 追焦、配置持久化、包围对焦、视频/HEVC、UI 60fps、触摸/Fn手势、遮罩、双显、音效
│   ├── kmod/                          # 纯 RAM 自定义 LUT / B门14bit / 原生4:3 / 视频编码 / STAPLE / 长曝控制内核模块与只读探针（a7r3_fl4.ko / a7r3_lut_probe.ko 等）
│   ├── entries/                       # 主线入口：demo_native_tab7.c 与实验性探测入口
│   └── legacy/                        # 已暂停开发的 MD3 / 早期示例归档（默认不参与编译）
├── tools/
│   ├── env_config.py                  # 加载可选 .env.local 环境变量
│   ├── a7r3_addon_console.py          # 统一交互式 / CLI 控制台
│   ├── win_usb_driver.py              # Windows 临时 libusb-win32 驱动切换与全量还原管理器
│   ├── win_driver/                    # 独立随附命令行助手 wdi-simple.exe（pbatard/libwdi v1.5.1, LGPL-3.0）
│   ├── build_addon.py                 # freestanding 编译 .so 与 ELF 严格校验
│   ├── build_lut_kmod.py              # freestanding 编译 .ko（a7r3_fl4.ko / 探针）与符号校验
│   ├── deploy_ram.py                  # 多重边界校验纯 RAM (/tmp_bt) 部署器
│   ├── export_sd_pack.py              # 一键打包固化入口所需的 sd_card/ (A7R3EXT/ + LUT/) 目录
│   ├── cube_to_zplook.py              # 离线批量拟合 lut_cubes/*.cube（或 --builtin-log-pack）为 ZPLOOK01 .zplook 包
│   ├── gen_dual_hud_payload.py        # 提取并校验 viewStlrec.uxc 生成运行时 dual_hud_payload.bin 与 dual_hud_v2_payload.bin
│   ├── deploy_probe_so.py             # 开发者用：独立热加载临时探针 .so（无需改主插件）
│   ├── gen_lut_view_font.py           # 生成 LUT 侧边浮窗 4-bit CJK 字模头文件（仅改字面文案时运行）
│   ├── gen_dcal_font.py               # 生成机背屏幕校色侧边浮窗 4-bit CJK 字模头文件
│   ├── gen_md3_assets.py              # （归档）仅 legacy MD3 使用
│   ├── vendor/pmca/                   # 内置精简版 USB/Senser 通信层（ma1co/Sony-PMCA-RE, MIT）
│   └── ram_loader/                    # 纯 RAM 注入助手（清洁室内置实现）
├── mobile/                            # 手机注入方案（Android + Termux，免 root）
│   ├── README.md                      # 手机端原理、安装、使用与故障排查
│   ├── install.sh                     # Termux 一键安装（依赖 + 汇编器自检 + inject 命令）
│   └── termux/                        # inject / 切模式 / 部署 / LLVM 汇编垫片
└── docs/
    ├── OPERATION_MANUAL.md            # 完整版操作手册：拓展功能逐项说明与排查
    ├── OPERATION_MANUAL_BEGINNER.md   # 小白版操作手册：只讲功能怎么用
    ├── ARCHITECTURE.md                # 总体架构、纯 RAM 注入与各模块实现思路
    ├── FIRMWARE_OFFSETS_V310.md       # A7R3 v3.10 互操作性地址偏移与通信协议笔记
    ├── TOOLS_AND_BUILD.md             # 工具链配置、编译约束、控制台命令与音频转码
    ├── LESSONS_LEARNED.md             # 实机调试踩坑记录与根因分析
    ├── TODO.md                        # 待办路线图与已知问题追踪
    └── AGENT_PROMPT.md                # 给 AI Agent 的环境准备与离线自检提示词
```

---

## 常见问题与排查

| 现象 / 提示 | 根因 | 解决方法 |
| --- | --- | --- |
| `未找到可用插件` 且无 LLVM | 删空了 `prebuilt/` 且未自行编译 | 恢复 [`prebuilt/demo_native_tab7_ram.so`](prebuilt/demo_native_tab7_ram.so)，或开发者安装 LLVM 后加 `--rebuild` |
| `未找到 A7R3 v3.10 系统库` | 触发源码编译但本机尚无 `firmware/lib/` | 连上相机运行 `one-click --rebuild` 或 `init-camera` 自动只读提取（使用预编译 `.so` 无需此步） |
| 一直提示处于 **MTP 模式** | 相机 USB 模式设为了 MTP / PC 遥控 | 相机 `MENU -> 设置 -> USB连接` 改为 **大容量存储 (Mass Storage)** |
| **注入中途拔线**导致电脑打不开存储卡 | 临时 `libusb-win32` 驱动尚未卸载 | 运行 `python tools/a7r3_addon_console.py restore-driver`（或在控制台选 `[8]`）自动还原为原生 `USBSTOR` |
| `pyusb` / `pycryptodomex` 缺失 | 尚未安装精简 Python 依赖 | 在仓库根目录执行 `pip install -r requirements.txt`（`pmca` 已内置，无需再克隆 `Sony-PMCA-RE`） |
| 菜单里「水平仪与直方图同显」**灰色不可选** | `/tmp_bt/dual_hud_payload.bin` 缺失或指纹校验失败（仅支持 v3.10） | 确认相机固件为 **ILCE-7RM3 v3.10**，重新运行一次 `one-click` / `deploy` 或 `gen-payload --from-camera` |
| 不关机直接恢复原厂菜单 | 需在线卸载 RAM 模块钩子 | 连线运行 `python tools/a7r3_addon_console.py quit`，或直接关闭相机开关重开 |

---

## 引用工程与致谢 (Credits & Acknowledgements)

本项目的实现建立在诸多开源工具与 Sony 相机逆向社区先行研究之上，完整依赖、作者与许可清单请见 **[CREDITS.md](CREDITS.md)**：

- **[ma1co/Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE)**（`ma1co`，MIT）：USB Service Mode 握手、Senser 终端与文件读写底层通道；
- **[pbatard/libwdi](https://github.com/pbatard/libwdi)**（LGPL-3.0）& **[mcuee/libusb-win32](https://github.com/mcuee/libusb-win32)**（GPL-3.0 / LGPL-3.0）：提供 Windows 一键自动换驱独立助手 `wdi-simple.exe`；
- **`ZV-E10-Custom-LUT`**（`dino2048`，MIT）：BIONZ X 4 管线自定义 LUT 架构、`ZVLOOK01`（`.bin`）风格包格式与随仓库附带的默认 18 组风格包 [`prebuilt/default-18.bin`](prebuilt/default-18.bin)；
- **[nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin)**（`nolan2628`）：`ZPLOOK01`（`.zplook`）64 组滤镜包规范、高光/阴影与 10%～200% 强度调节及单色保护思路参考（本仓库为 A7R3 v3.10 双 Bank ABI v2 清洁室适配重写实现）；
- **[Bigrabbit057/sony-a7r3-creative-studio](https://github.com/Bigrabbit057/sony-a7r3-creative-studio)**（`Bigrabbit057`）：A7R3 双显 HUD 与显存结构研究参考（本项目均采用清洁室重写，未复用其代码）；
- **[PCIEARIA/A6400-Extra-Menu](https://github.com/PCIEARIA/A6400-Extra-Menu)**（`PCIEARIA`）：CXD90045 同代机身功能思路参考（VPH 3×3 CCM 屏幕校色方向、UI 60fps 帧步长与动画加速思路、实时 LUT 浮窗交互对比；本仓库 A7R3 v3.10 均为纯内存 / 纯 GOT 清洁室独立实现）；
- **[ivica00/bionz-x-research](https://github.com/ivica00/bionz-x-research)**（`ivica00`）：BIONZ X / CXD90045 视频编码管线、`Imola` HEVC/AVC 参数与前端 8-bit YC 硬件边界研究参考；
- **[Derek2011cc](https://github.com/Derek2011cc/A7M3-Firmware-QEMU-Boot-Experiment)**（*A7M3-Firmware-QEMU-Boot-Experiment* / *a7m3-QEMU-shell* / *a7m3-connect-shell*）与 **[chocotan](https://github.com/chocotan/a7c2-qemu)**（*a7c2-qemu* / *a7m3-qemu* / *zve10-qemu*）：QEMU 固件仿真、OSD 渲染与纯内存注入方法论参考；
- **[robinshie/Sony_A7M3](https://github.com/robinshie/Sony_A7M3)**、**DavidBuchanan314**（*ILCE-7M4-RE*）、**Lost-week-1025**（*CXD90045-FPSU*）、**YuuLuo**（*a7c2-service-preload*）：Sony Alpha 分区、符号与服务模式先行研究；
- **[LLVM / Clang + LLD](https://github.com/llvm/llvm-project)** 与 **[Keystone Engine](https://github.com/keystone-engine/keystone)**：ARMv7-A 交叉编译与远程跳板汇编工具链。

---

## 文档导航与参与贡献

- **[完整版操作手册（详细版）(docs/OPERATION_MANUAL.md)](docs/OPERATION_MANUAL.md)**
- **[小白版操作手册 (docs/OPERATION_MANUAL_BEGINNER.md)](docs/OPERATION_MANUAL_BEGINNER.md)**
- **[相机变砖免责与合规声明 (DISCLAIMER.md)](DISCLAIMER.md)**
- **[二次开发、Issue 与 PR 规范 (CONTRIBUTING.md)](CONTRIBUTING.md)**
- **[引用工程、外部依赖与致谢 (CREDITS.md)](CREDITS.md)**
- [总体架构与各模块实现思路 (docs/ARCHITECTURE.md)](docs/ARCHITECTURE.md)
- [A7R3 v3.10 逆向偏移与协议笔记 (docs/FIRMWARE_OFFSETS_V310.md)](docs/FIRMWARE_OFFSETS_V310.md)
- [工具链配置、编译约束与部署指南 (docs/TOOLS_AND_BUILD.md)](docs/TOOLS_AND_BUILD.md)
- [实机调试踩坑记录与根因分析 (docs/LESSONS_LEARNED.md)](docs/LESSONS_LEARNED.md)
- [待办路线图与已知问题 (docs/TODO.md)](docs/TODO.md)
- [给 AI Agent 的环境准备与离线自检提示词 (docs/AGENT_PROMPT.md)](docs/AGENT_PROMPT.md)
- [手机注入方案（Android + Termux，免 root）(mobile/README.md)](mobile/README.md)

---

## 开源协议

本仓库原创代码与文档自本次协议变更起以 **[GPL-3.0](LICENSE)** 开源（此前已发布的版本仍按 MIT 提供，不可追溯撤回）。内置的 `tools/vendor/pmca/` 保留其上游 MIT 许可声明并按 GPL-3.0 组合分发；`tools/win_driver/wdi-simple.exe` 按上游 LGPL-3.0 / GPL-3.0 独立分发。完整第三方组件与依赖许可清单见 [CREDITS.md](CREDITS.md)。

---

## 支持项目

如果你喜欢本项目并觉得它对你有帮助，欢迎扫码支持（支付宝 / 微信支付）。

收到的资金将全部用于该项目的持续推进或相关项目的开发，希望大家多多支持，减轻一些 token 压力。

![支持项目收款码](docs/images/support-qr.png)
