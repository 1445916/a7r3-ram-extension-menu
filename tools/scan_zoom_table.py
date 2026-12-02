#!/usr/bin/env python3
"""Scan live camera memory for the stock ZoomParameter ratio table.

Uses the already-deployed /tmp_bt/sdk_show_hex reader (max 256 bytes per call).
The table is the u16 sequence 100,110,120,130,150,170,200,230,270,310,350,400.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from a7r3_addon_console import open_service_session  # noqa: E402

TABLE = [100, 110, 120, 130, 150, 170, 200, 230, 270, 310, 350, 400]
PAT = struct.pack("<%dH" % len(TABLE), *TABLE)


def read_mem(sh, addr: int, size: int) -> bytes:
    out = bytearray()
    cur = addr
    left = size
    while left > 0:
        n = min(256, left)
        txt = sh("/tmp_bt/sdk_show_hex 0x%x %d" % (cur, n))
        digits = "".join(ch for ch in txt if ch in "0123456789abcdefABCDEF")
        if len(digits) < n * 2:
            break
        out += bytes.fromhex(digits[: n * 2])
        cur += n
        left -= n
    return bytes(out)


def scan(sh, addr: int, size: int) -> list[int]:
    blob = read_mem(sh, addr, size)
    hits = []
    start = 0
    while True:
        i = blob.find(PAT, start)
        if i < 0:
            break
        hits.append(addr + i)
        start = i + 1
    return hits


def module_base(sh, needle: str) -> int:
    pid = sh("/bin/busybox pidof im.elf").strip().split()[0]
    maps = sh("/bin/busybox cat /proc/%s/maps" % pid)
    for line in maps.splitlines():
        if needle in line and "r-xp" in line:
            return int(line.split("-")[0], 16)
    raise SystemExit("module %s not found" % needle)


def main() -> int:
    ctx, backend, sh = open_service_session(force=True)
    try:
        obj = module_base(sh, "libObj.so")
        print("libObj base 0x%x" % obj)
        vm_bytes = read_mem(sh, obj + 0x012D4C04, 4)
        vm = struct.unpack("<I", vm_bytes)[0]
        print("view manager 0x%x" % vm)
        head = read_mem(sh, vm, 0x400)
        print("vm words:", [hex(x) for x in struct.unpack("<8I", head[:32])])
        slots_addr = struct.unpack("<I", head[0x20:0x24])[0]
        slots = read_mem(sh, slots_addr, 39 * 16)
        for i in range(39):
            v, vid = struct.unpack("<II", slots[i * 16 + 4 : i * 16 + 12])
            if not v:
                continue
            print("slot %2d view=0x%08x id=0x%x" % (i, v, vid))
            for base, size in ((v, 0x800), (v - 0x400, 0x400)):
                hits = scan(sh, base, size)
                for h in hits:
                    print("   table hit at 0x%08x (view%+d)" % (h, h - v))
                    info = read_mem(sh, h - 0x10, 0x40)
                    print("   ctx:", " ".join("%02x" % b for b in info))
    finally:
        ctx.__exit__(None, None, None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
