#!/usr/bin/env python3
"""Print the newest addon.log lines matching a substring."""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from a7r3_addon_console import open_service_session  # noqa: E402


def main() -> int:
    pat = sys.argv[1] if len(sys.argv) > 1 else "SDK_"
    tail = sys.argv[2] if len(sys.argv) > 2 else "400"
    ctx, backend, sh = open_service_session(force=True)
    try:
        print("files:", sh("ls /tmp_bt"))
        out = sh("/bin/busybox tail -n %s /tmp_bt/addon.log" % tail)
        lines = [l for l in out.splitlines() if pat in l]
        print("matched:", len(lines))
        for line in lines[-int(sys.argv[3] if len(sys.argv) > 3 else 12):]:
            print(line)
    finally:
        ctx.__exit__(None, None, None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
