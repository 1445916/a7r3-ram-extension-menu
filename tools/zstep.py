#!/usr/bin/env python3
"""Fire the stock ZoomParameter stepper once (mode 1 up, 2 down) on camera."""
from __future__ import annotations

import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from a7r3_addon_console import open_service_session  # noqa: E402


def main() -> int:
    mode = sys.argv[1] if len(sys.argv) > 1 else "1"
    ctx, backend, sh = open_service_session(force=True)
    try:
        sh("touch /tmp_bt/dbg")
        sh("echo -n %s > /tmp_bt/zstep" % mode)
        time.sleep(1.5)
        out = sh("/bin/busybox tail -n 200 /tmp_bt/addon.log")
        hits = [l for l in out.splitlines()
                if "ZCALL" in l or "ZOK" in l or "ZSET" in l or "NOMAG" in l]
        print("hits:", len(hits))
        for line in hits[-8:]:
            print(line)
    finally:
        ctx.__exit__(None, None, None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
