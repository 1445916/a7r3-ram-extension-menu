# 随仓库内置预编译插件 (`prebuilt/`)

本目录随仓库直接附带纯原创、零 Sony 固件字节的预编译产物：

| 文件 | 用途 | 大小 | SHA-256 |
| --- | --- | --- | --- |
| `demo_native_tab7_ram.so` | 第 7 大类拓展菜单主插件（含 4 主页 + 7 原生二级菜单、**DISP同显增强 V2（`0x29` 全信息+常亮电池+水平仪+左移直方图，`0x2a` 水平仪+左移直方图）**、**实时取景 5 模式示波器（640 宽 UYVY + VDF 1:1 同步零闪烁 + 自动避让左侧竖栏 + 黑底大字页自动隐藏 + 视频 `CH1`/`CH2` 音量条避让）**、**八向圆形快捷菜单**、**包围对焦侧栏浮窗与围绕焦点模式**、曝光补偿波轮二级菜单与长按按键+任意波轮调 EV、相册显示增强（相册焦点 + 独立 `DISP` 5 模式原生 `640×320` 示波器套件与右下角合焦清晰度评分）、Fn 菜单触摸与取景上滑呼出/下滑关闭/上半屏滑轮、扩展长曝档位、统一 `CONFIG.CFG` 配置持久化、STAPLE 追踪增强开关、机背屏幕校色、LUT 二级菜单与 1/4 屏 LUT/校色实时浮窗（含系统事件同步退让）、视频/H.265 增强 + **4K/1080p H.264 4:2:2 8-bit/伪 10-bit** + DCV 柔和 50% + 视频降噪关闭 + 录制红框提示、机背屏 60fps 实时取景、5GHz Wi-Fi（含 SDIO TXGLOM/RXCHAIN 双向聚合加速与 1024×680@30fps 高清无线图传）、14-bit B门、原生 4:3、相对影调与 PP7/PP8/PP10 实测 `scoef[8]` + 177 点暗部加密兼容 LUT、SD 自加载兼容，源码入口 [`src/entries/demo_native_tab7.c`](../src/entries/demo_native_tab7.c)） | `540,012 bytes` | `50847f16cca07ba52d4917abea1228aa0c2680f39b5ce9d9a421187a702207f0` |
| `a7r3_fl4.ko` | 纯 RAM 4 管线 Ping-Pong ABI v2 内核模块（`av-cam.bin` 129/177 点暗部加密相对 Gamma / 色彩矩阵 / 原厂 `coef[8]` 观测与恢复 / 3D 网格 + 实测 PP/Log 曲线指纹识别 + B 门 14-bit RAW + 原生 4:3 画幅 + 视频/H.265 编码参数 + 4K/1080p H.264 4:2:2 8-bit/伪 10-bit + 视频降噪关闭 + STAPLE 追踪增强拍照/视频控制 + 拓展长曝 `S2` 机身按键拦截控制，仅运行期生效） | `40,800 bytes` | `bbeb36891131f3c6e727cbeaaf07aed9db117c036f47ce2aa290df5c92d08cf2` |
| `a7r3_lut_probe.ko` | Stage 1 只读内核地址/指令指纹校验探针（全点位匹配校验后自动 `rmmod`） | `6,380 bytes` | `3346b620f554524ea9ef9adfb043af97f35864dbac1bc8c9dea3b79461c4f147` |
| `default-18.bin` | 默认 18 组胶片/创意 LUT 风格包（`ZVLOOK01` 格式，来自 `dino2048/ZV-E10-Custom-LUT`，MIT 许可详见 [`LICENSE-default-18-MIT.txt`](LICENSE-default-18-MIT.txt)） | `38,832 bytes` | `10324993f97fbacf9772739eb8afb8ac84bbd7f244bb5510ac8b588d3d13484f` |
| `a7r3-log-rec709.zplook` | 内置 7 组 S-Log2 / S-Log3 / HLG 直出 Rec.709 与胶片还原 LUT 包（`ZPLOOK01` 格式，由 [`tools/cube_to_zplook.py`](../tools/cube_to_zplook.py) 基于真机实测 PP 曲线与 4 级硬件实拍硅片标定生成，GPL-3.0） | `18,256 bytes` | `3a8123155be4db52a06dea03e0f625c84a107ab94feac59ca5c4038ecc3b9eaa` |

## 合规与使用说明

1. **零专有资产**：以上 `.so` 与 `.ko` 均由本仓库基于 GPL-3.0 协议编写的原创 C/汇编源码 freestanding 交叉编译生成，内部**不包含任何** Sony 固件二进制、系统字库或布局资产（水平仪+直方图同显载荷在运行时从用户自己的相机按需提取至 `/tmp_bt/dual_hud_payload.bin`）；`default-18.bin` 仅包含数学 LUT 色彩系数矩阵，依据上游 MIT 协议随目录附带 [`LICENSE-default-18-MIT.txt`](LICENSE-default-18-MIT.txt)。
2. **开箱即用**：普通用户直接双击根目录 `一键注入拓展菜单.bat`（或运行 `python tools/a7r3_addon_console.py one-click`）时，会自动使用 `prebuilt/demo_native_tab7_ram.so` + `prebuilt/a7r3_fl4.ko` + `prebuilt/default-18.bin` 完成纯 RAM 注入与 LUT 加载——**无需联网拉取 `.so`，无需安装 LLVM，也无需手动拷卡**；若只需纯用户态功能，可附加 `--no-lut`。
3. **开发者重新编译**：如修改过 `src/` 源码，运行 `python tools/a7r3_addon_console.py build`（或 `python tools/build_lut_kmod.py`）会生成新的 `build/` 产物；当 `build/` 下存在对应产物时将优先使用本地编译版。
