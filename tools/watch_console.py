#!/usr/bin/env python3
"""Stream the camera's kernel console to a host file.

The camera reboots when im.elf faults, which wipes /tmp and /log, so the only
way to see the fault is to be reading the kernel console at the moment it
happens. This helper sends `cat /proc/kmsg` on the service terminal and keeps
whatever arrives (including a partial oops before USB drops).

Usage (from dst-menu/):
    python tools/watch_console.py --seconds 300 --out build/crash_console.log
"""
from __future__ import annotations

import argparse
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from a7r3_addon_console import (  # noqa: E402
    ensure_service_terminal,
    open_usb_drivers,
    require_usb_runtime,
)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--seconds", type=float, default=300.0)
    ap.add_argument("--out", default="build/crash_console.log")
    args = ap.parse_args()

    require_usb_runtime()
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)

    driver_ctx = open_usb_drivers()
    driver = driver_ctx.__enter__()
    try:
        dev = ensure_service_terminal(driver, force=False)
        dev.writeTerminal(b"cat /proc/kmsg\n")
        deadline = time.monotonic() + args.seconds
        total = 0
        with out.open("wb") as fh:
            while time.monotonic() < deadline:
                try:
                    chunk = dev.readTerminal()
                except Exception as exc:  # USB dropped: that *is* the signal
                    fh.write(f"\n[!] terminal read failed: {exc}\n".encode())
                    fh.flush()
                    break
                if not chunk:
                    time.sleep(0.02)
                    continue
                fh.write(chunk)
                fh.flush()
                total += len(chunk)
                if b"abort" in chunk or b"Oops" in chunk or b"kernel BUG" in chunk:
                    fh.write(b"\n[!] fault marker seen\n")
                    fh.flush()
        print(f"captured {total} bytes -> {out}")
    finally:
        driver_ctx.__exit__(None, None, None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
