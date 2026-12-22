# A7R3 v3.10 固化入口一键部署与操作指南

> 适用机型：**Sony ILCE-7RM3 v3.10**（其他机型/固件版本会被严格拦截）。  
> 适用分支：`feat/persistent-entry-flash`。

---

## 1. 方案原理

本方案只在相机闪存里写入**一个通用加载器**和一个预加载指向文件，后续更新功能插件只需替换 SD 卡文件，**无需再刷闪存**：

| 位置 | 内容 | 作用 |
| --- | --- | --- |
| `/etc/ld.so.preload`（16 B） | `/etc/A7R3PRE.SO\n` | 动态链接器在进程启动时加载入口库 |
| `/etc/A7R3PRE.SO`（13,776 B） | 通用加载器（SHA-256 `bdc0cf60...`，MD5 `35df4669...`） | 仅在 `im.elf` 内生效；① 将设置第 7 页原「认证标识」纯内存改名为「**一键注入**」（兼容冷启动 `PLT0`）；② 点击后通过 **2 MiB 匿名 `mmap`** 临时缓冲读取 SD 卡 `A7R3EXT\PLUGIN.SO`，写回 `/tmp_bt/a7r3_plugin.so` 校验并释放缓冲后再 `dlopen()` |
| `/dev/nflasha5` 头部 64 B | **必须全零**（MD5 `3b5d3c7d207e37dceeedd301e35e2e58`） | 禁用 WBI 休眠快启快照，确保每次开机都是冷启动，防止热启动跳过 `/etc/ld.so.preload` 或覆盖状态 |
| SD 卡 `A7R3EXT\` + `LUT\` | `PLUGIN.SO` / `FL4.KO` / `LUT_PRB.KO` / `DUALHUD.BIN` / `DUALHUD2.BIN` / `LUT\*` | 拓展菜单主插件与资源（由 `feat/native-tab7-a1` 的 `tools/export_sd_pack.py` 生成） |

> 为什么必须清零 `/dev/nflasha5` 头部 64 字节？  
> 索尼机身使用 WBI 休眠快照（存放在 `/dev/nflasha5`）加速热开机。若头部 64 B 为有效快照头，开机时会直接恢复旧内存镜像，**跳过** `/etc/ld.so.preload`（导致「一键注入」不生效），并可能引发状态不一致/覆盖。将其清零为全零后强制走冷启动，已实机验证稳定可靠。  
> **注意**：只清零前 **64 字节**（`bs=64 count=1`），**严禁**清零整个分区或 512 字节！

---

## 2. 一键脚本用法

### Windows 直接双击
双击仓库根目录的 **`一键固化入口.bat`**（自动执行 `python tools/install_persistent_entry.py install`）。

### 命令行
```bash
# 一键安装 / 升级 / 检查（推荐，含自动备份、RAM 自检、YES 二次确认与 nflasha5 64B 清零）
python tools/install_persistent_entry.py install

# 仅只读检查当前相机状态（零写入）
python tools/install_persistent_entry.py check

# 单独检查并清零 /dev/nflasha5 头部 64 字节（自动先备份原 64 B）
python tools/install_persistent_entry.py zero-wbi

# 已有 nflasha10 备份时跳过全盘备份
python tools/install_persistent_entry.py install --skip-backup

# 安装完成后自动冷重启
python tools/install_persistent_entry.py install --reboot

# 回滚卸载固化入口（删除 /etc/ld.so.preload 与 /etc/A7R3PRE.SO）
python tools/install_persistent_entry.py restore
```

### `install` 自动执行的步骤
0. **运行前风险提示与首次确认**：打印闪存写入/失保/变砖/`nflasha5` 清零风险声明，需输入大写 **`AGREE`** 才会开始连接相机（`check` 只读模式不提示）；实际写闪存前还需输入大写 **`YES`** 二次确认。
1. **连接并校验机型**：必须为 ILCE-7RM3 v3.10，取不到型号直接中止。
2. **校验本地入口库**：确认 `build/a7r3_loader_preload.so` SHA-256 等于 `bdc0cf60c7b85d07c12e551f2ba77e5b4c2486701d29fc65025edeb64f4d99b4`（如缺失请先运行 `tools/build_entry_artifacts.sh preload`）。
3. **只读巡检现状**：输出 `/etc/A7R3PRE.SO`、`/etc/ld.so.preload`、`/etc/a7r3_off`、`/dev/nflasha5` 头部 64B 是否全零、以及 `im.elf` 是否加载了最新 inode。
4. **完整备份 `/dev/nflasha10`**（仅写 `/tmp_bt` 内存，输出到 `build/camera_dump/`，可通过 `--skip-backup` 跳过）。
5. **RAM-only 自检**：临时上传至 `/tmp_bt` 并执行 `LD_PRELOAD` 探测，必须返回 `ram_md5_ok: True` 和 `PRELOAD_OK`；失败则立即中止，绝不写入闪存。
6. **人工确认**：列出本次实际要执行的闪存写入项，输入大写 **`YES`** 才继续（也可加 `--approved-flash` 跳过交互）。
7. **写入/原子替换 `/etc/A7R3PRE.SO`**：缺失走 `lib`，旧版走 `upgrade`（写 `/etc/A7R3PRE.NEW` → `sync` → MD5 校验 → `mv -f` → `sync` → 再次 MD5 校验），已是新版自动跳过。
8. **启用 `/etc/ld.so.preload`**：缺失则创建并校验 MD5；已正确则跳过；若发现非预期内容则中止拒绝覆盖。
9. **检查并清零 `/dev/nflasha5` 头部 64 B**：
   - 已经全零（MD5 `3b5d3c7d207e37dceeedd301e35e2e58`）则跳过；
   - 非零时**先**将原 64 B 读取备份到 `build/camera_dump/nflasha5_head64_<时间>.bin`（MD5 校验），再执行：
     `/bin/busybox dd if=/dev/zero of=/dev/nflasha5 bs=64 count=1` → `/bin/busybox sync`
   - 再次回读校验 MD5 必须等于 `3b5d3c7d207e37dceeedd301e35e2e58`。
10. **冷重启提示**：提示彻底冷重启（或直接输入 `y` 执行 `/bin/busybox reboot`）。

---

## 3. SD 卡文件准备

在主分支（`feat/native-tab7-a1`）生成 SD 卡包：
```bash
python tools/build_addon.py
python tools/export_sd_pack.py --clean
```
将生成的 `sd_card/` 下的 **`A7R3EXT/`** 与 **`LUT/`** 两个文件夹完整复制到 SD 卡根目录即可。

> **升级插件不需要重刷固化入口**：入口库不锁定 `PLUGIN.SO` 哈希，且支持最大 `2 MiB - 1` 字节插件。后续只要替换 SD 卡上的 `A7R3EXT/PLUGIN.SO` 即可。

---

## 4. 验证方法

1. 插卡**彻底冷重启**相机（若刚替换过 `/etc/A7R3PRE.SO`，务必拔插电池或执行 `reboot`）。
2. 进入相机 **MENU → 设置 → 第 7 页**：原「认证标识」应已显示为 **「一键注入」**。
3. 点击「一键注入」确认加载，屏幕提示 `EXT LOADED` 后按 `MENU` 查看第 7 大类拓展菜单，且再次回到设置第 7 页仍保持显示「一键注入」。
4. 若需要查看加载日志，切回服务模式检查：
   - `python tools/install_persistent_entry.py check` 应显示 `im.elf` **已加载当前版本**（无 `(deleted)`）且 `/dev/nflasha5 64B` **全零**。
   - `/tmp_bt/a7r3_loader.log` 应依次包含：`SDK_LDR_CAP=0x200000`、`SDK_LDR_TMPFS_OK`、`SDK_LDR_PLUGIN_LEN=...`、`SDK_LDR_WRITE_OK`、`SDK_LDR_DLOPEN_OK`。

---

## 5. 回滚与应急禁用

- **一键回滚**：
  ```bash
  python tools/install_persistent_entry.py restore
  ```
  删除 `/etc/ld.so.preload` 与 `/etc/A7R3PRE.SO`，冷重启后完全恢复原厂启动流程。
- **临时禁用（不删库）**：创建 `/etc/a7r3_off` 后冷重启，入口库构造函数检测到该文件会立即返回，不做任何 hook。
- **关于 BusyBox v1.13.4**：机身 BusyBox **不支持** `dd conv=notrunc`、`hexdump`、`od`、`df`、`stat`，手工排查 `/dev/nflasha5` 头部请使用：
  ```bash
  /bin/busybox dd if=/dev/nflasha5 bs=64 count=1 2>/dev/null | /bin/busybox md5sum
  # 全零应输出: 3b5d3c7d207e37dceeedd301e35e2e58  -
  ```
