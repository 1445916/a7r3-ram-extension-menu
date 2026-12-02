#!/usr/bin/env python3
"""Locate the live ZoomParameter instance behind the playback zoom view.

Strategy: the ZoomParameter keeps its 18-detent ratio table in a heap vector.
The instance stores begin/end/capacity at +0x24/+0x28/+0x2C. So we scan the
zoom view object for heap pointers, then check each candidate for a
begin/end pair whose contents start with the stock ratio table.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from a7r3_addon_console import open_service_session  # noqa: E402

TABLE = [100, 110, 120, 130, 150, 170, 200, 230, 270, 310, 350, 400, 460, 510, 580]
PAT = struct.pack("<%dH" % len(TABLE), *TABLE)


def read_mem(sh, addr: int, size: int) -> bytes:
    out = bytearray()
    cur, left = addr, size
    while left > 0:
        n = min(256, left)
        txt = sh("/tmp_bt/sdk_show_hex 0x%x %d" % (cur, n))
        digits = "".join(ch for ch in txt if ch in "0123456789abcdefABCDEF")
        if len(digits) < n * 2:
            return bytes(out)
        out += bytes.fromhex(digits[: n * 2])
        cur += n
        left -= n
    return bytes(out)


def read_word(sh, addr: int) -> int | None:
    b = read_mem(sh, addr, 4)
    if len(b) != 4:
        return None
    return struct.unpack("<I", b)[0]


def module_base(sh, needle: str, perm: str = "r-xp") -> int:
    pid = sh("/bin/busybox pidof im.elf").strip().split()[0]
    maps = sh("/bin/busybox cat /proc/%s/maps" % pid)
    for line in maps.splitlines():
        if needle in line and perm in line:
            return int(line.split("-")[0], 16)
    raise SystemExit("module %s (%s) not found" % (needle, perm))


def main() -> int:
    ctx, backend, sh = open_service_session(force=True)
    try:
        obj = module_base(sh, "libObj.so")
        vm = read_word(sh, obj + 0x012D4C04)
        print("libObj 0x%x vm 0x%x" % (obj, vm or 0))
        head = read_mem(sh, vm, 0x400)
        slots_addr = struct.unpack("<I", head[0x20:0x24])[0]
        slots = read_mem(sh, slots_addr, 39 * 16)
        top_view = 0
        for i in range(39):
            v, vid = struct.unpack("<II", slots[i * 16 + 4 : i * 16 + 12])
            if v:
                print("slot %2d view=0x%08x id=0x%x" % (i, v, vid))
                if vid == 0xD3:
                    top_view = v
        if not top_view:
            print("!! not in zoom view (no 0xd3); enter zoom and retry")
            return 2
        print("zoom view object 0x%x" % top_view)
        dump = read_mem(sh, top_view, 0x8000)
        print("dump %d bytes" % len(dump))
        seen = set()
        for off in range(0, len(dump) - 4, 4):
            q = struct.unpack("<I", dump[off : off + 4])[0]
            if q < 0x1000 or q in seen:
                continue
            if not (0x00010000 <= q < 0x30000000):
                continue
            seen.add(q)
            hdr = read_mem(sh, q + 0x20, 0x10)
            if len(hdr) != 0x10:
                continue
            begin, end = struct.unpack("<II", hdr[4:12])
            if not (0x10000 <= begin < 0x30000000) or end <= begin or end - begin > 0x200:
                continue
            blob = read_mem(sh, begin, min(end - begin, 0x40))
            if blob.startswith(PAT):
                ratio = struct.unpack("<H", read_mem(sh, q + 0x0A, 2))[0]
                print("ZoomParameter candidate 0x%08x (view%+d) begin=0x%x end=0x%x ratio=%d"
                      % (q, off, begin, end, ratio))
                print("   inst:", " ".join("%02x" % b for b in read_mem(sh, q, 0x40)))
        print("done, %d pointers probed" % len(seen))
        # Second pass: the magnification info struct the stock steps through has
        # ratio (u16) at +0xA, detent count at +0xC and current index at +0xD.
        full = [100, 110, 120, 130, 150, 170, 200, 230, 270, 310, 350, 400, 460, 510, 580, 640, 720, 800]
        for off in range(0, len(dump) - 0x20, 2):
            ratio = struct.unpack("<H", dump[off + 0xA : off + 0xC])[0]
            n = dump[off + 0xC]
            idx = dump[off + 0xD]
            if n == 18 and idx < 18 and ratio == full[idx]:
                print("mag candidate view+%d (0x%08x) ratio=%d idx=%d" % (off, top_view + off, ratio, idx))
                print("   ctx:", " ".join("%02x" % b for b in dump[off : off + 0x20]))
            elif n == 18 and idx < 18:
                print("loose n=18 view+%d ratio=%d idx=%d" % (off, ratio, idx))
    finally:
        ctx.__exit__(None, None, None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
