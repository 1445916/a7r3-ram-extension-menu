# 5 GHz 热点（写 Backup 配置）

> 这是本插件唯一会**写 flash** 的功能。默认关闭，开关在「拓展菜单 → 第 2 页 → 启用 5GHz 热点」。

## 为什么必须写配置

A7R3 的无线模块是 Murata Type 1DR（Broadcom BCM4339，1×1 802.11ac，硬件支持 5 GHz），
但出厂区域配置只放行 2.4 GHz。限制分三层，前两层都在无线芯片上电初始化时生效：

| 层 | 位置 | 是否可纯内存 | 说明 |
|---|---|---|---|
| ① P2P GO band | `libNetService.so` 三处 `movs r1,#1` → `#2` | ✅ 可以 | 插件每次开机在内存里改，不写盘 |
| ② NVRAM 监管表 | Backup `0x00A50006`（`09`=纯 2.4G，`02`=含 5G） | ❌ 不行 | 上电时由固件直接读 Backup，用户态没有可拦截点 |
| ③ GO 频点 | Backup `0x013E0022`（`band,channel`） | ❌ 不行 | 同上 |

所以第 ① 层常驻内存补丁，②③ 层只能写 Backup —— 和 A6400 / ZV-E10 / A9 的公开方案一致。

## 写入的内容

| Backup ID | 出厂值 | 5 GHz 值 | 含义 |
|---|---|---|---|
| `0x01071563` | `00` | `01` | 高功率 NVRAM 目录 |
| `0x00A50006` | `09` | `02` | NVRAM 表索引 → `bcm4339_H_02.txt`（`ccode=XR,regrev=76`，含 36–64 / 149–165 信道） |
| `0x013E0022` | `01 0b` | `02 5f` | P2P GO band=2（5 GHz）、channel=95（ch149） |

写入由相机自带的 `/usr/bin/bk.elf` 完成（`w <id> <bytes>` … `s`），插件只负责调用，不自己解析 Backup 格式。

## 操作

1. 第 2 页 → 「启用 5GHz 热点」→ 选「开」（等 3–5 秒，切勿断电）
2. **关机再开机**：无线模块只在上电时读一次 Backup
3. 手机连相机热点，系统信息里应显示 5 代 / 433 Mbps

回退：同一项选「关」（写回 `09 / 00 / 01 0b` 并落盘），再重启。
「恢复全部默认设置」也会顺带回退 5 GHz 配置。

## 风险

- 只改**配置项**，不碰固件分区、不碰 `/usr`，也不动 WBI；
- 唯一的真实风险是**写入过程中断电**导致 `Backup.bin` 不完整（相机自带 `Backup.bak`，通常可回滚）；
- 写完后如果相机行为异常，用菜单「关」回退；连菜单都进不去时可参考 `tools/wifi5g_setup.py restore`。

## 日志标记

| 标记 | 含义 |
|---|---|
| `SDK_WFC_DETECT=0x1` | 开机读 Backup 发现已是 5 GHz 配置 |
| `SDK_WFC_APPLY` / `SDK_WFC_APPLY_RC=` | 正在写入 / 写入返回码 |
| `SDK_WFC_RESTORE` / `SDK_WFC_RESTORE_RC=` | 正在回退 / 回退返回码 |
| `SDK_WFC_NOOP=` | 状态已是目标值，未重复写盘 |
| `SDK_WFB_BASE=` / `SDK_WFB_PATCH=` / `SDK_WFB_ON` | 第 ① 层内存补丁生效 |
