# 给 Agent 的执行提示词

把下面「提示词正文」整段复制给 Agent 即可。Agent 应在仓库根目录工作。

---

## 提示词正文

你要在本仓库（Sony α7R III / ILCE-7RM3 固件 v3.10 纯 RAM 拓展菜单工具）里完成环境准备和离线自检。按顺序执行，每一步都要看到真实输出再进行下一步。

**第 1 步：确认代码版本**
- 运行 `git status` 和 `git log --oneline -3`，记录当前提交号。
- 如果工作区有未提交改动，先告诉用户，不要丢弃或覆盖。

**第 2 步：准备 Python 环境**
- 要求 Python 3.10 或更高。运行 `python --version`，不满足就停下并报告。
- 在仓库根目录执行：`python -m venv .venv`，然后激活它，再执行 `pip install -r requirements.txt`。
- 精简版 MIT `pmca` 通信层已内置于 `tools/vendor/pmca/`，**无需**再单独克隆 `Sony-PMCA-RE`。

**第 3 步：配置本机路径**
- 把 `.env.example` 复制为 `.env.local`（该文件已被 gitignore）。
- 填写 `A7R3_LLVM_BIN`：指向含 `clang`、`ld.lld`、`llvm-readelf` 的目录（需要 LLVM 16 或更高）。
- `A7R3_FW_LIB_DIR` 和 `A7R3_UXC_PATH` 暂时可以留空，它们需要相机数据，要等第 5 步之后。
- 不要把 `.env.local` 的内容提交或输出到日志。

**第 4 步：离线自检和编译**
- 运行 `python tools/a7r3_addon_console.py check`。所有项必须是 `[OK]`。有任何 `[FAIL]` 或报错，停下，把完整输出报告给用户，不要自行绕过。
- 运行 `python tools/a7r3_addon_console.py build`，记录结果和退出码。

**第 5 步：需要相机时必须先问用户**
- 下面这些操作会连接相机，并让相机进入 Service Mode，必须先得到用户明确同意：`init-camera`、`deploy`、`open`。
- 得到同意后，才能运行 `init-camera`。它只读取固件文件并做 MD5 校验，不写入相机和闪存。成功后它会把库保存到 `./firmware/lib`，之后再把 `A7R3_FW_LIB_DIR` 指向这个目录。
- 相机型号读取失败时，不要自行加 `--force`。先报告，等用户决定。

**硬性规则**
- 不要执行 `git commit`、`git push`，除非用户明确要求。
- 不要修改 `firmware/` 目录下的文件，也不要把它加入版本控制。
- 不要修改 `patch_viewstlrec` 里的指纹校验，也不要添加绕过开关。
- 任何一步失败，都停止后续步骤，报告失败的命令、完整输出和退出码。

**最终报告格式**
1. 当前提交号和工作区状态。
2. 每一步的结果：通过 / 失败 / 跳过，并附关键输出。
3. 哪些是离线验证的，哪些是硬件验证的。没有连接相机，就明确写「硬件未测试」。
4. 需要用户决定的事项。

---

## 常用快捷入口（给用户与维护者）
- Windows 用户无需手动运行 Zadig：将相机设为 **大容量存储 (MSC)** 连线后，直接双击 `一键注入拓展菜单.bat`（自动提权 → 自动绑定临时 `libusb-win32` → 如缺失则自动只读初始化并编译 → 纯 RAM 注入 → 自动卸载全部临时驱动并恢复原生 `USBSTOR`）。
- 命令行等效指令：`python tools/a7r3_addon_console.py one-click`；手动清理恢复驱动：`python tools/a7r3_addon_console.py restore-driver`。
- `.env.local`、`firmware/` 与 `experiments/` 都是每台机器自己准备的，不随仓库分发；USB 通信层已内置于 `tools/vendor/pmca/`。

---

## 自定义 `.cube` LUT 批量转换与打包（给 Agent 的操作手册）

当用户要求「转换 `.cube`」「打包自定义 LUT」或把 `.cube` 文件放进了仓库根目录的 `lut_cubes/` 时，**直接按以下步骤执行**，不要手写临时转换脚本：

1. **确认输入位置与源色彩空间规则**：
   - 默认输入目录为 `lut_cubes/`（如不存在先创建；单包最多 `64` 个 `.cube`）。
   - `tools/cube_to_zplook.py` 默认使用 `--source auto`，优先级如下：
     1. **子目录分类**（推荐且优先级最高）：`lut_cubes/std/`（常规创意风格/Rec.709）、`lut_cubes/slog2/`、`lut_cubes/slog3/`、`lut_cubes/hlg/`；
     2. **文件名关键词识别**（大小写不敏感）：含 `slog3` / `s-log3` / `s_log3` / `sl3` → `slog3`；含 `slog2` / `s-log2` / `s_log2` / `sl2` → `slog2`；含 `hlg` → `hlg`；其余 → `std`；
     3. 如果用户明确告知了全部 `.cube` 的输入色彩空间（例如全都是 S-Log3），显式传入 `--source slog3`（或 `std` / `slog2` / `hlg`）覆盖自动判断。

2. **检查依赖与一键打包**：
   - 运行 `python -c "import numpy"` 检查 `numpy`；若未安装，提示用户或征得同意后执行 `pip install numpy`。
   - **默认目录无参一键打包**（扫描 `lut_cubes/`，输出到 `build/custom-cubes.zplook`，若 `sd_card/LUT/` 已存在还会自动同步拷贝一份过去）：
     ```bash
     python tools/cube_to_zplook.py
     ```
   - 如需指定源空间、输出路径或单文件转换：
     ```bash
     python tools/cube_to_zplook.py --source slog3 -o build/my-slog3.zplook
     python tools/cube_to_zplook.py path/to/look.cube --source std --name "Kodak 2383" -o build/kodak.zplook
     ```
   - 如需连同固件/插件整包一起刷新固化入口 SD 卡目录，随后运行：
     ```bash
     python tools/export_sd_pack.py --clean
     ```
     （只要不传 `--lut`，`export_sd_pack.py` 会自动把 `prebuilt/default-18.bin`、`prebuilt/a7r3-log-rec709.zplook` 以及 `build/custom-cubes.zplook` 一并写入 `sd_card/LUT/`。）

3. **回报输出并指引用户上机使用**：
   - 读取命令打印的每个 LUT 的 `id`、`name`、`flags` 与 OKLab `mean_dE` / `skin` / `gray` 指标并向用户汇报。
   - 告知用户后续操作：把生成的 `.zplook`（或 `sd_card/LUT/`）复制到 SD 卡根目录 **`/LUT/`**，在相机按 `MENU` → 第 7 大类「拓展菜单」→ 第 3 页「自定义 LUT 设置」二级菜单第 1 页点击 **「刷新SD卡LUT包」**，再用 **「切换 LUT 包」** 选到对应包即可；若含 S-Log2/3 或 HLG 还原风格，提醒用户在同一页将 **「影调模式/PP叠加」** 设为 **「全PP+Log直出」**。

4. **红线**：
   - **禁止**把用户私有的 `.cube` 源文件或 `build/*.zplook` 提交进 git（已在 `.gitignore` 中排除）。
