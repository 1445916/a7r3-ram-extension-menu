# A7R3 Extension Tool — desktop prototype （桌面端原型）

Tauri 2 + React 前端壳 + Python sidecar 后端的原型，演示「界面点按钮 → sidecar 执行 → 进度/日志事件回传界面」整条链路。后端复用仓库现有的 Python 工具链（`tools/a7r3_addon_console.py` 等），没有重写注入逻辑。

## 结构

```text
desktop/
├── backend/sidecar.py      # JSON 行协议 sidecar（stdin/stdout），方法见下
├── src/                    # React + CSS 前端（无额外 UI 库，手写样式）
│   ├── api.ts              # Tauri invoke 封装；浏览器预览时走模拟后端
│   ├── App.tsx             # 控制台：状态卡 / 操作按钮 / 步骤进度 / 日志终端
│   └── styles.css
└── src-tauri/              # Rust 外壳：拉起 sidecar、转发事件、方法调用
    └── src/main.rs
```

协议：请求 `{"id":1,"method":"check_env","params":{}}`；响应 `{"id":1,"type":"response","ok":true,"result":{...}}`；进度/日志为无 id 的事件 `{"type":"event","event":"step|log","data":{...}}`，Rust 侧以 `backend-event` 事件名转发给前端。

sidecar 方法：`ping`、`check_env`、`demo`（不连相机的模拟七步流程）、`lut_scan`、`lut_convert`、`sfx_probe`、`sfx_convert`、`one_click`、`status`、`lut_stat`、`restore_driver`、`quit_plugin`。真实方法都是对现有控制台命令的流式转发，子进程输出逐行变成 `log` 事件。

## 工作台页面

- **LUT 转换**：扫描仓库 `lut_cubes/` 并按子目录/文件名自动识别源空间（创意 / S-Log2 / S-Log3 / HLG）；可整包生成 `build/custom-cubes.zplook`、单个 `.cube`（可改源空间与显示名称）、自选文件夹打包，或重新生成内置 Log/HLG 还原包到 `build/`。底层调用现有 `tools/cube_to_zplook.py`（需要 `numpy`），日志实时回传到界面终端。
- **快门音效工作台**：选择 MP3 或 WAV 音频，显示格式/采样率/声道/时长；可设置起始秒、保留时长（默认 0.65 秒，最长 1.30 秒）、音量增益与自动峰值归一化，输出固定为相机支持的 24 kHz 单声道 16-bit WAV（默认写到仓库 `build/shutter_sfx/`，也可自选输出文件夹）。WAV 在 sidecar 内部解码（支持 8/16/24/32-bit PCM 与浮点、多声道混单声道）；MP3 等其他格式通过系统 `ffmpeg` 解码（找不到时会明确报错，可用环境变量 `A7R3_FFMPEG` 指定路径）。选文件/文件夹走 Tauri dialog 插件的原生对话框。

## 运行（开发模式，需要本机有 Python、Node、Rust）

```powershell
cd desktop
npm install
npm run tauri dev        # 启动 Vite + Tauri 窗口，自动拉起 sidecar
```

- 界面里的「演示一键注入」只走模拟七步，不碰相机/驱动，可以随便点。
- 「真机一键注入 / 恢复驱动 / 卸载插件」会真的执行现有控制台命令（带确认框），请确认相机为 ILCE-7RM3 v3.10、电量充足后再用。
- 只想看界面、不装 Rust：`npm run dev` 后在普通浏览器打开 `http://127.0.0.1:5173`，前端会自动进入模拟后端模式。

仓库根目录的定位：sidecar 通过 `--root` 参数接收仓库根路径；Rust 侧从环境变量 `A7R3_REPO_ROOT`、当前目录或 exe 路径向上查找 `tools/a7r3_addon_console.py`。Python 解释器可通过 `A7R3_PYTHON` 指定（默认 Windows 用 `py` 启动器）。

## 构建 exe / 安装包（开发机验证用）

```powershell
cd desktop
npm install
powershell -ExecutionPolicy Bypass -File backend\build_sidecar.ps1   # PyInstaller onedir 打包 sidecar
powershell -ExecutionPolicy Bypass -File prepare_bundle.ps1          # 组装 bundle-resources/（sidecar + tools/ + prebuilt/ + src/ ...）
npm run tauri build -- --no-bundle   # 仅生成可执行文件验证
# 或完整离线安装包（NSIS，含 WebView2 离线安装模式，约 316 MiB）：
npm run tauri build
```

打包后的启动逻辑（`src-tauri/src/main.rs`）：优先从资源目录启动冻结的 `backend/a7r3-sidecar.exe`（`--root` 指向资源根，其下有 `tools/`、`prebuilt/` 等真实文件，工具脚本用 `__file__` 解析路径不受影响）；找不到时才回退开发模式的系统 Python。冻结 exe 被工具脚本以 `sys.executable <script>.py` 方式再调用时，`sidecar.py` 的分发逻辑会用 `runpy` 直接运行该脚本（见 `_dispatch_script_mode`）。

## 距离「零环境依赖」正式交付还差什么（待办）

1. 给主 exe、sidecar 与安装包做代码签名，并在应用清单声明管理员权限（替代 `.bat` 提权；当前原型未提权，真机驱动操作需另行验证）。
2. 把 MP3 解码用的 FFmpeg 一并随包分发（当前原型靠系统 PATH 上的 FFmpeg，找不到会在快门音效页明确报错）。
3. LLVM 重新编译只做开发者模式（检测外部 LLVM），消费版只用预编译产物（当前包含 `src/` 仅为完整性，不提供界面入口）。
4. 在无 Python 的干净虚拟机上做一遍完整验收（当前仅以清空 PATH 中 Python 的方式做过等效验证：已安装应用与冻结 sidecar 均正常启动）。

本原型已经验证：前端与 Rust 构建、冻结 sidecar 的协议往返（ping/环境检查 11 项就绪/LUT 扫描/声音转换）、冻结解释器运行控制台离线自检、Tauri 离线安装包（静默安装后资源布局正确、`backend/a7r3-sidecar.exe` + `tools/` + `prebuilt/` 就位）、无 Python PATH 下已安装应用启动并拉起冻结 sidecar，以及浏览器预览下的点击演示流程。
