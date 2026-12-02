#!/usr/bin/env python3
"""Inject synthetic front-dial messages and report the rawkey log lines.

The A7R3 front dial in playback-zoom emits w0=0x10000016 with w2=+-24 and a
second release message with w2=0. Posting the same four words on the main
input queue is what a7r3_input_send_raw4 does on camera.
"""
from __future__ import annotations

import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from a7r3_addon_console import open_service_session  # noqa: E402

PRESS = "10000016 0 18 0"
RELEASE = "10000016 0 0 0"


def put(sh, text: str) -> str:
    return sh("echo -n '%s' > /tmp_bt/rawkey" % text)


def main() -> int:
    steps = int(sys.argv[1]) if len(sys.argv) > 1 else 3
    payload = sys.argv[2] if len(sys.argv) > 2 else "18"
    ctx, backend, sh = open_service_session(force=True)
    try:
        sh("/bin/busybox touch /tmp_bt/dbg")
        for _ in range(steps):
            put(sh, "10000016 0 %s 0" % payload)
            time.sleep(0.4)
            put(sh, RELEASE)
            time.sleep(0.4)
        tail = sh("/bin/busybox tail -n 200 /tmp_bt/addon.log")
        hits = [l for l in tail.splitlines() if "SDK_RAWKEY" in l or "SDK_SENDKEY" in l]
        print("rawkey lines:", len(hits))
        for line in hits[-6:]:
            print(line)
    finally:
        ctx.__exit__(None, None, None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
