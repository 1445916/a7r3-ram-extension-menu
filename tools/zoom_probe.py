#!/usr/bin/env python3
"""Watch the live ZoomParameter: read ratio/index, optionally inject dial turns.

Usage: zoom_probe.py [detents] [+1|-1]
Reads the instance located by find_zoom_param.py (view+1856) via sdk_show_hex.
"""
from __future__ import annotations

import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from a7r3_addon_console import open_service_session  # noqa: E402


def read_mem(sh, addr: int, size: int) -> bytes:
    out = bytearray()
    cur, left = addr, size
    while left > 0:
        n = min(256, left)
        txt = ""
        for _ in range(3):
            try:
                txt = sh("/tmp_bt/sdk_show_hex 0x%x %d" % (cur, n), timeout=8)
                break
            except Exception:  # noqa: BLE001 - terminal is flaky, retry
                time.sleep(0.4)
        digits = "".join(ch for ch in txt if ch in "0123456789abcdefABCDEF")
        if len(digits) < n * 2:
            break
        out += bytes.fromhex(digits[: n * 2])
        cur += n
        left -= n
    return bytes(out)


def view_of(sh, slot_addr: int) -> tuple[int, int]:
    b = read_mem(sh, slot_addr, 16)
    if len(b) < 16:
        return 0, 0
    _, view, vid, _ = struct.unpack("<4I", b)
    return view, vid


def main() -> int:
    turns = int(sys.argv[1]) if len(sys.argv) > 1 else 0
    mag_addr = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0x0878A198
    payload = sys.argv[3] if len(sys.argv) > 3 else "18"
    ctx, backend, sh = open_service_session(force=True)
    try:
        sh("/bin/busybox touch /tmp_bt/dbg")
        b = read_mem(sh, mag_addr, 0x30)
        print("mag @0x%x len=%d" % (mag_addr, len(b)))
        if len(b) >= 0x30:
            ratio = struct.unpack("<H", b[0x0A:0x0C])[0]
            cnt, idx = b[0x0C], b[0x0D]
            print("before ratio=%d count=%d idx=%d" % (ratio, cnt, idx))
        for _ in range(abs(turns)):
            step = payload if turns > 0 else "-24"
            sh("echo -n '10000016 0 %s 0' > /tmp_bt/rawkey" % step)
            time.sleep(0.35)
            sh("echo -n '10000016 0 0 0' > /tmp_bt/rawkey")
            time.sleep(0.35)
        b = read_mem(sh, mag_addr, 0x30)
        if len(b) >= 0x30:
            ratio = struct.unpack("<H", b[0x0A:0x0C])[0]
            cnt, idx = b[0x0C], b[0x0D]
            print("after  ratio=%d count=%d idx=%d" % (ratio, cnt, idx))
        tail = sh("/bin/busybox tail -n 400 /tmp_bt/addon.log")
        raw = [l for l in tail.splitlines() if "SDK_RAWKEY" in l]
        print("rawkey lines:", len(raw))
    finally:
        ctx.__exit__(None, None, None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
