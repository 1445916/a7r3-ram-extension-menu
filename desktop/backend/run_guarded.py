#!/usr/bin/env python3
"""Run status/lut-stat/quit inside a complete guarded service session.

Why this exists: the standalone console subcommands assume the temporary
libusb-win32 drivers are already bound (e.g. right after one-click with
--keep-driver). After a normal one-click the drivers are restored, the
camera falls back to plain Mass Storage, and a bare `status` cannot
enumerate it. A working session needs the full two-phase flow used by
action_one_click:

  1. SonyDriverGuard binds libusb0 to whatever is currently plugged in
     (Mass Storage 0BFF or an already-Service 0336/02A9).
  2. open_service_session switches MSC -> Service Mode; while waiting for
     the senser device to appear, the on_wait_senser callback binds
     libusb0 to the freshly appeared 0336/02A9 (this callback is what the
     plain subcommands lack, and why they fail after a driver restore).
  3. Guard exit restores the stock drivers again.

This helper replicates that session and then performs the requested
action, printing exactly what the console subcommands print so the
sidecar's output parsers keep working.
Usage: run_guarded.py <repo_root> <status|lut-stat|quit>
"""
import os
import sys
from pathlib import Path


def main() -> int:
    # The console subcommands normally run via main(), which reconfigures
    # stdio to UTF-8; replicate that here so captured output stays parseable.
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except Exception:
            pass
    if len(sys.argv) != 3:
        print("usage: run_guarded.py <repo_root> <status|lut-stat|quit>", file=sys.stderr)
        return 2
    root = Path(sys.argv[1]).resolve()
    action = sys.argv[2]
    if action not in ("status", "lut-stat", "quit"):
        print(f"unknown action: {action}", file=sys.stderr)
        return 2
    tools = root / "tools"
    for entry in (tools, tools / "vendor"):
        if str(entry) not in sys.path:
            sys.path.insert(0, str(entry))
    os.chdir(root)

    import a7r3_addon_console as console
    from win_usb_driver import SonyDriverGuard, ensure_service_mode_driver_ready

    seen_senser: set[int] = set()
    wait_cb = (lambda: ensure_service_mode_driver_ready(seen_senser)) if console.is_windows_host() else None

    with SonyDriverGuard(auto_restore=True):
        driver_ctx, backend, sh = console.open_service_session(force=False, on_wait_senser=wait_cb)
        try:
            pid = console.get_im_pid(sh)
            print(f"[+] 相机已连接，主进程 im.elf PID={pid}")
            if action == "status":
                full_log = console.read_log(sh)
                if not full_log.strip():
                    print("[*] 当前 /tmp_bt/addon.log 为空（本轮开机尚未部署过插件）。")
                    return 0
                console.print_hook_summary(full_log)
                tail = "\n".join(full_log.splitlines()[-20:])
                print("\n--- 最近日志 (tail 20) ---")
                print(tail)
                return 0
            if action == "lut-stat":
                return int(console.cmd_lut_stat(backend, sh) or 0)
            # quit
            console.safe_quit(sh)
            return 0
        finally:
            driver_ctx.__exit__(None, None, None)


if __name__ == "__main__":
    raise SystemExit(main())
