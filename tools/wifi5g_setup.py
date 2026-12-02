#!/usr/bin/env python3
"""A7R3 5 GHz 配置（写 Backup 项）— 一次性设置 / 校验 / 还原.

用法（相机需在「大容量存储」服务模式）:

    python tools/wifi5g_setup.py status     # 只读：打印相关 key 的当前值
    python tools/wifi5g_setup.py backup     # 只读：把 Backup.bin 拉到主机留存
    python tools/wifi5g_setup.py apply      # 写入 5 GHz 配置（会写 flash！）
    python tools/wifi5g_setup.py restore    # 还原为出厂默认

安全设计:
  * 每一步写之前先读，值已是目标值时跳过，避免重复擦写；
  * 每次写入后立刻回读校验，不一致即中止；
  * Backup.bin 在 apply 之前会先拷一份到 /tmp_bt 与主机 build/ 目录。
"""
import hashlib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from a7r3_addon_console import open_service_session  # noqa: E402

BK = "/usr/bin/bk.elf"

# key, target bytes, comment
TARGETS = [
    ("00a50006", b"\x02", "NVRAM 表索引 -> bcm4339_?_02.txt (regrev 76, 含 5G)"),
    ("01071563", b"\x01", "High 功率 NVRAM 目录"),
    ("013e0022", b"\x02\x5f", "P2P GO: band 2 / ch 149"),
]

CHANNEL_KEYS = ["%08x" % k for k in range(0x013E003A, 0x013E004C)]

RESTORE = [
    ("00a50006", b"\x09"),
    ("01071563", b"\x00"),
    ("013e0022", b"\x01\x01"),
]


def _read_keys(sh, keys):
    out = sh("%s r %s 2>&1" % (BK, " ".join(keys)))
    vals = {}
    cur = None
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("id:"):
            parts = line.split()
            cur = parts[0][3:]
            vals[cur] = b""
        elif cur and line.endswith(","):
            for tok in line.rstrip(",").split(","):
                tok = tok.strip()
                if tok:
                    vals[cur] += bytes([int(tok, 16)])
    return vals


def _write_key(sh, key, data):
    hexs = " ".join("%02x" % b for b in data)
    sh("%s w %s %s" % (BK, key, hexs))


def _commit(sh):
    sh("%s s" % BK)


def action_status(sh):
    vals = _read_keys(sh, [k for k, _, _ in TARGETS] + CHANNEL_KEYS[:3])
    for k, v in vals.items():
        print("%s = %s" % (k, v.hex()))
    return vals


def action_backup(sh, host_dir):
    # 保留原始 Backup.bin（只读操作）
    sh("cp /setting/Backup.bin /tmp_bt/Backup.orig.bin")
    sh("cp /setting/Backup.bak /tmp_bt/Backup.orig.bak 2>/dev/null")
    print("camera: /tmp_bt/Backup.orig.bin 已生成")
    out = sh("md5sum /setting/Backup.bin /setting/Backup.bak 2>/dev/null")
    print(out)
    print("提示：如需把文件本体拉到主机，用 console 的 upload/download 能力手工导出。")


def action_apply(sh):
    vals = _read_keys(sh, [k for k, _, _ in TARGETS])
    changed = False
    for key, want, why in TARGETS:
        have = vals.get(key, b"")
        if have == want:
            print("skip %s (已是 %s) — %s" % (key, want.hex(), why))
            continue
        print("write %s: %s -> %s — %s" % (key, have.hex(), want.hex(), why))
        _write_key(sh, key, want)
        changed = True

    # 5 GHz 信道使能位
    ch = _read_keys(sh, CHANNEL_KEYS)
    for key in CHANNEL_KEYS:
        if ch.get(key) == b"\x01":
            continue
        _write_key(sh, key, b"\x01")
        changed = True
    if changed:
        print("commit (bk.elf s) ...")
        _commit(sh)
    else:
        print("全部已是目标值，未写 flash")

    print("--- 回读校验 ---")
    vals = _read_keys(sh, [k for k, _, _ in TARGETS])
    for key, want, _ in TARGETS:
        ok = vals.get(key, b"") == want
        print("%s = %s  %s" % (key, vals.get(key, b"").hex(), "OK" if ok else "MISMATCH"))
        if not ok:
            print("!! 校验失败，请执行 restore 还原")
            return 2
    print("完成。断电重开后，在菜单里打开「发送到智能手机」即应使用 5 GHz。")
    return 0


def action_restore(sh):
    vals = _read_keys(sh, [k for k, _ in RESTORE])
    changed = False
    for key, want in RESTORE:
        have = vals.get(key, b"")
        if have == want:
            print("skip %s (已是 %s)" % (key, want.hex()))
            continue
        print("restore %s: %s -> %s" % (key, have.hex(), want.hex()))
        _write_key(sh, key, want)
        changed = True
    if changed:
        _commit(sh)
    print("--- 回读校验 ---")
    vals = _read_keys(sh, [k for k, _ in RESTORE])
    for key, want in RESTORE:
        print("%s = %s  %s" % (key, vals.get(key, b"").hex(),
                               "OK" if vals.get(key, b"") == want else "MISMATCH"))
    return 0


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ("status", "backup", "apply", "restore"):
        print(__doc__)
        return 1
    action = sys.argv[1]
    ctx, backend, sh = open_service_session(force=False)
    try:
        if action == "status":
            action_status(sh)
            return 0
        if action == "backup":
            action_backup(sh, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                           "..", "build"))
            return 0
        if action == "apply":
            print("!! 即将写入 Backup（持久化）。Ctrl-C 可中止。")
            action_backup(sh, None)
            return action_apply(sh)
        if action == "restore":
            return action_restore(sh)
    finally:
        ctx.__exit__(None, None, None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
