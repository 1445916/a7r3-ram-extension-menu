#!/usr/bin/env python3
"""Plan C: stage the preload library onto the camera's /etc (nflasha10) with read-back checks.

Stages (run one at a time, each needs its own flag):
  ram       RAM-only test: upload the lib to /tmp_bt (tmpfs), run one busybox command with LD_PRELOAD, remove it.
            No flash write.
  lib       FLASH WRITE: create /etc/A7R3PRE.SO (13776 B). ld.so does not read it yet, so no effect on processes.
  upgrade   FLASH WRITE: atomically replace existing /etc/A7R3PRE.SO via /etc/A7R3PRE.NEW (verify md5 -> mv -> verify md5).
            Does NOT touch /etc/ld.so.preload.
  activate  FLASH WRITE: create /etc/ld.so.preload with "/etc/A7R3PRE.SO\\n". From now on every NEW dynamic
            process loads the lib (ld.so reads this file per exec). Then one busybox command checks that the
            camera still runs new processes.
  restore   FLASH WRITE: busybox rm -f /etc/ld.so.preload /etc/A7R3PRE.SO (single documented restore command).

Every camera command must fullmatch the allow-list below; nothing else is sent. Read-back: md5 of each written
file on the camera must equal the local md5.

Usage (NOT run without the user's approval for the stage):
  python3 -I tools/camera_dump/preload_write.py <stage> --approved-stage
"""
import hashlib
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
LIB = REPO / "build" / "a7r3_loader_preload.so"
LIB_SHA = "bdc0cf60c7b85d07c12e551f2ba77e5b4c2486701d29fc65025edeb64f4d99b4"
RAM_LIB = "/tmp_bt/a7r3pre_test.so"
ETC_LIB = "/etc/A7R3PRE.SO"
ETC_NEW = "/etc/A7R3PRE.NEW"
ETC_PRE = "/etc/ld.so.preload"
PRE_TEXT = b"/etc/A7R3PRE.SO\n"
CHUNK = 64
STAGES = ("ram", "lib", "upgrade", "activate", "restore")

_HEX = r"(?:\\x[0-9a-f]{2}){1,%d}" % CHUNK
ALLOW = {
    "md5": re.compile(r"/bin/busybox md5sum (?P<p>/tmp_bt/a7r3pre_test\.so|/etc/A7R3PRE\.SO|/etc/A7R3PRE\.NEW|/etc/ld\.so\.preload)"),
    "ram_create": re.compile(re.escape(f": > {RAM_LIB}")),
    "ram_append": re.compile(r"echo -ne '%s' >> %s" % (_HEX, re.escape(RAM_LIB))),
    "ram_run": re.compile(re.escape(f"LD_PRELOAD={RAM_LIB} /bin/busybox echo PRELOAD_OK")),
    "ram_rm": re.compile(re.escape(f"/bin/busybox rm -f {RAM_LIB}")),
    "etc_lib_create": re.compile(re.escape(f": > {ETC_LIB}")),
    "etc_lib_append": re.compile(r"echo -ne '%s' >> %s" % (_HEX, re.escape(ETC_LIB))),
    "etc_new_create": re.compile(re.escape(f": > {ETC_NEW}")),
    "etc_new_append": re.compile(r"echo -ne '%s' >> %s" % (_HEX, re.escape(ETC_NEW))),
    "etc_new_mv": re.compile(re.escape(f"/bin/busybox mv -f {ETC_NEW} {ETC_LIB}")),
    "etc_new_rm": re.compile(re.escape(f"/bin/busybox rm -f {ETC_NEW}")),
    "etc_pre_write": re.compile(r"echo -ne '(?:\\x[0-9a-f]{2}){1,32}' > %s" % re.escape(ETC_PRE)),
    "etc_lib_exists": re.compile(r"/bin/busybox ls -l %s" % re.escape(ETC_LIB)),
    "etc_pre_exists": re.compile(r"/bin/busybox ls -l %s" % re.escape(ETC_PRE)),
    "activate_probe": re.compile(r"/bin/busybox md5sum /etc/A7R3PRE\.SO"),
    "restore": re.compile(re.escape(f"/bin/busybox rm -f {ETC_PRE} {ETC_LIB}")),
    "sync": re.compile(r"/bin/busybox sync"),
}


def assert_cmd(cmd: str) -> None:
    for rx in ALLOW.values():
        if rx.fullmatch(cmd):
            return
    raise ValueError(f"not in the preload-write allow-list: {cmd!r}")


def hex_cmds(data: bytes, mode: str, target: str):
    """Yield echo commands writing data to target. mode 'create' is handled separately by the caller."""
    for i in range(0, len(data), CHUNK):
        part = data[i:i + CHUNK]
        esc = "".join(f"\\x{b:02x}" for b in part)
        yield f"echo -ne '{esc}' >> {target}"


_MD5_RE = re.compile(r"\b([0-9a-f]{32})\b")


def camera_md5(sh, path: str) -> str:
    cmd = f"/bin/busybox md5sum {path}"
    assert_cmd(cmd)
    m = _MD5_RE.search(sh(cmd, timeout=120))
    if not m:
        raise RuntimeError(f"no md5 for {path}")
    return m.group(1)


def must_not_exist(sh, path: str, probe_rx_key: str) -> None:
    cmd = f"/bin/busybox ls -l {path}"
    assert_cmd(cmd)
    out = sh(cmd, timeout=30)
    if "No such file" not in out and path in out and "total" not in out:
        raise RuntimeError(f"{path} already exists; refusing to overwrite: {out!r}")


def run_stage(sh, stage: str) -> dict:
    result = {"stage": stage}
    lib = LIB.read_bytes()
    if hashlib.sha256(lib).hexdigest() != LIB_SHA:
        raise RuntimeError("preload lib sha mismatch; refuse to stage")

    if stage == "ram":
        cmd = f": > {RAM_LIB}"; assert_cmd(cmd); sh(cmd, timeout=30)
        for cmd in hex_cmds(lib, "append", RAM_LIB):
            assert_cmd(cmd); sh(cmd, timeout=60)
        got = camera_md5(sh, RAM_LIB)
        result["ram_md5_ok"] = got == hashlib.md5(lib).hexdigest()
        run = f"LD_PRELOAD={RAM_LIB} /bin/busybox echo PRELOAD_OK"
        assert_cmd(run)
        result["ram_run_output"] = sh(run, timeout=60).strip()
        cmd = f"/bin/busybox rm -f {RAM_LIB}"; assert_cmd(cmd); sh(cmd, timeout=30)
        return result

    if stage == "lib":
        must_not_exist(sh, ETC_LIB, "etc_lib_exists")
        cmd = f": > {ETC_LIB}"; assert_cmd(cmd); sh(cmd, timeout=30)
        for cmd in hex_cmds(lib, "append", ETC_LIB):
            assert_cmd(cmd); sh(cmd, timeout=60)
        cmd = "/bin/busybox sync"; assert_cmd(cmd); sh(cmd, timeout=60)
        got = camera_md5(sh, ETC_LIB)
        result["etc_lib_md5_ok"] = got == hashlib.md5(lib).hexdigest()
        result["etc_lib_md5"] = got
        return result

    if stage == "upgrade":
        want_md5 = hashlib.md5(lib).hexdigest()
        cmd = f"/bin/busybox ls -l {ETC_LIB}"; assert_cmd(cmd)
        ls_out = sh(cmd, timeout=30)
        if "No such file" in ls_out or ETC_LIB not in ls_out:
            raise RuntimeError(f"{ETC_LIB} does not exist; use 'lib' stage instead")
        cmd = f": > {ETC_NEW}"; assert_cmd(cmd); sh(cmd, timeout=30)
        for cmd in hex_cmds(lib, "append", ETC_NEW):
            assert_cmd(cmd); sh(cmd, timeout=60)
        cmd = "/bin/busybox sync"; assert_cmd(cmd); sh(cmd, timeout=60)
        new_md5 = camera_md5(sh, ETC_NEW)
        if new_md5 != want_md5:
            rm_cmd = f"/bin/busybox rm -f {ETC_NEW}"; assert_cmd(rm_cmd); sh(rm_cmd, timeout=30)
            raise RuntimeError(f"staged {ETC_NEW} md5 mismatch: got {new_md5}, want {want_md5}")
        mv_cmd = f"/bin/busybox mv -f {ETC_NEW} {ETC_LIB}"; assert_cmd(mv_cmd); sh(mv_cmd, timeout=60)
        cmd = "/bin/busybox sync"; assert_cmd(cmd); sh(cmd, timeout=60)
        final_md5 = camera_md5(sh, ETC_LIB)
        result["etc_lib_md5_ok"] = final_md5 == want_md5
        result["etc_lib_md5"] = final_md5
        return result

    if stage == "activate":
        must_not_exist(sh, ETC_PRE, "etc_pre_exists")
        cmd = f"echo -ne '{''.join(f'\\x{b:02x}' for b in PRE_TEXT)}' > {ETC_PRE}"
        assert_cmd(cmd); sh(cmd, timeout=30)
        cmd = "/bin/busybox sync"; assert_cmd(cmd); sh(cmd, timeout=60)
        got = camera_md5(sh, ETC_PRE)
        result["etc_pre_md5_ok"] = got == hashlib.md5(PRE_TEXT).hexdigest()
        # first NEW dynamic process after activation: must still run and print
        probe = "/bin/busybox md5sum /etc/A7R3PRE.SO"
        assert_cmd(probe)
        result["probe_after_activate"] = sh(probe, timeout=120).strip()
        return result

    if stage == "restore":
        cmd = f"/bin/busybox rm -f {ETC_PRE} {ETC_LIB}"; assert_cmd(cmd); sh(cmd, timeout=60)
        cmd = "/bin/busybox sync"; assert_cmd(cmd); sh(cmd, timeout=60)
        result["ls_pre_after_restore"] = sh(f"/bin/busybox ls -l {ETC_PRE}", timeout=30).strip()
        return result

    raise ValueError(stage)


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2 or argv[0] not in STAGES or argv[1] != "--approved-stage":
        print(f"usage: preload_write.py {{{'|'.join(STAGES)}}} --approved-stage")
        return 2
    stage = argv[0]
    sys.path.insert(0, str(REPO / "tools"))
    import a7r3_addon_console as con  # the repo's service-mode session
    driver_ctx, _, sh = con.open_service_session(force=False)
    try:
        res = run_stage(sh, stage)
    finally:
        driver_ctx.__exit__(None, None, None)
    for k, v in res.items():
        print(f"{k}: {v}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
