#!/usr/bin/env python3
"""Read-only full backup of /dev/nflasha10 through a small uploaded helper (plan C prerequisite).

Why: the flash policy in CLAUDE.md needs a full read-back backup of nflasha10 before any write. The camera's
BusyBox has no base64/od/head/awk and the read-only recon forbids pipes, so the bytes need a helper.

Steps (each camera command must match the allow-list below, otherwise the run aborts):
  1. md5 of /dev/nflasha10 (read-only)
  2. upload nf10_dump (ARM ELF, 5 KB) into /tmp_bt (tmpfs = RAM, never flash), check its md5
  3. read 3072 blocks of 4096 bytes, each CRC32-checked
  4. md5 of /dev/nflasha10 again; it must equal step 1 and the assembled dump
Writes nothing to flash. The helper only opens /dev/nflasha10 O_RDONLY.

NOT RUN on a camera. The 'live' subcommand needs --approved-camera-upload; without it the script refuses.

Usage:
  python3 -I tools/camera_dump/nf10_backup.py build [--out DIR]
  python3 -I tools/camera_dump/nf10_backup.py plan  [--out DIR]     (prints the upload commands, no camera)
  python3 -I tools/camera_dump/nf10_backup.py live --approved-camera-upload --out DIR   (camera; not used yet)
"""
import argparse
import datetime
import hashlib
import json
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE / "nf10_dump.c"
LD = HERE / "nf10.ld"
DEV = "/dev/nflasha10"
DEV_SIZE = 12582912
BLK = 4096
DEV_BLOCKS = DEV_SIZE // BLK          # 3072
REMOTE = "/tmp_bt/nf10h"              # tmpfs (RAM); the camera's /tmp_bt is not flash
UPLOAD_CHUNK = 64                     # bytes per printf command
MAX_ELF = 8192

# Every camera command must fullmatch one of these. Nothing else is ever sent.
_ALLOW = {
    "md5_dev": re.compile(r"/bin/busybox md5sum /dev/nflasha10"),
    "md5_remote": re.compile(r"/bin/busybox md5sum /tmp_bt/nf10h"),
    "chmod": re.compile(r"/bin/busybox chmod 755 /tmp_bt/nf10h"),
    "create": re.compile(r": > /tmp_bt/nf10h"),
    # The camera has no printf applet; ash 'echo -ne' with \xHH escapes was verified to write NUL and 0xFF bytes.
    "append": re.compile(r"echo -ne '((?:\\x[0-9a-f]{2}){1,%d})' >> /tmp_bt/nf10h" % UPLOAD_CHUNK),
    "run": re.compile(r"/tmp_bt/nf10h (?P<blk>0|[1-9][0-9]{0,3})"),
    "cleanup": re.compile(r"/bin/busybox rm -f /tmp_bt/nf10h"),   # tmpfs only, never /etc or /tmp
}


def assert_camera_cmd(cmd: str) -> None:
    for key, rx in _ALLOW.items():
        m = rx.fullmatch(cmd)
        if m:
            if key == "run" and int(m.group("blk")) >= DEV_BLOCKS:
                raise ValueError(f"block out of range: {cmd!r}")
            return
    raise ValueError(f"not in the nf10 backup allow-list: {cmd!r}")


def check_elf(data: bytes) -> None:
    assert len(data) <= MAX_ELF, f"helper too large: {len(data)}"
    assert data[:4] == b"\x7fELF", "not ELF"
    assert data[4] == 1 and data[5] == 1, "not ELF32 little-endian"
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    assert e_type == 2 and e_machine == 40, f"not ARM EXEC: type={e_type} machine={e_machine}"
    phoff = struct.unpack_from("<I", data, 28)[0]
    phentsize, phnum = struct.unpack_from("<HH", data, 42)
    loads = []
    for i in range(phnum):
        p_type = struct.unpack_from("<I", data, phoff + i * phentsize)[0]
        assert p_type not in (2, 3), "helper must be static (no PT_DYNAMIC / PT_INTERP)"
        if p_type == 1:
            _off, _va, _pa, filesz, memsz = struct.unpack_from("<IIIII", data, phoff + i * phentsize + 4)
            loads.append((filesz, memsz))
    # Same shape as the sibling helper that runs on the camera: one loadable segment, no bss.
    assert len(loads) == 1 and loads[0][0] == loads[0][1], f"need one PT_LOAD without bss: {loads}"


# Prebuilt helper asset shipped with the desktop app (end-user machines have
# no clang). Rebuild only in a dev environment and update the pin together.
HELPER_ASSET = HERE / "nf10_dump.elf"
EXPECTED_HELPER_SHA256 = "31dfa99954b8875a54935bd88a3f15e8b67fdb2daeacfdd45c31f5d29d9dcb5d"


def build_helper(out_dir: Path) -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    stripped = out_dir / "nf10_dump.elf"
    if HELPER_ASSET.is_file():
        data = HELPER_ASSET.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        if digest != EXPECTED_HELPER_SHA256:
            raise RuntimeError(
                f"bundled nf10 helper SHA-256 mismatch: got={digest}, "
                f"expected={EXPECTED_HELPER_SHA256}; please reinstall the app"
            )
        check_elf(data)
        if stripped.resolve() != HELPER_ASSET.resolve():
            stripped.write_bytes(data)
        return stripped
    linked = out_dir / "nf10_dump_linked.elf"
    cc = [
        "clang", "--target=arm-linux-gnueabi", "-march=armv7-a", "-mfloat-abi=soft", "-O2", "-std=gnu99",
        "-Wall", "-Wextra", "-Werror", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-ffunction-sections", "-fdata-sections", "-nostdlib", "-fuse-ld=lld", "-static",
        f"-Wl,-T,{LD}", "-Wl,-z,max-page-size=4096", "-Wl,--gc-sections", "-o", str(linked), str(SRC),
    ]
    subprocess.run(cc, check=True)
    subprocess.run(["llvm-objcopy", "--strip-all", str(linked), str(stripped)], check=True)
    data = stripped.read_bytes()
    check_elf(data)
    return stripped


def upload_plan(elf: bytes):
    cmds = [f": > {REMOTE}"]
    for i in range(0, len(elf), UPLOAD_CHUNK):
        chunk = elf[i:i + UPLOAD_CHUNK]
        cmds.append(f"echo -ne '{''.join(f'\\x{b:02x}' for b in chunk)}' >> {REMOTE}")
    cmds.append(f"/bin/busybox chmod 755 {REMOTE}")
    cmds.append(f"/bin/busybox md5sum {REMOTE}")
    for c in cmds:
        assert_camera_cmd(c)
    return cmds


_MD5_RE = re.compile(r"\b([0-9a-f]{32})\b")


def device_md5(sh, dev: str = DEV) -> str:
    cmd = f"/bin/busybox md5sum {dev}"
    assert_camera_cmd(cmd)
    m = _MD5_RE.search(sh(cmd, timeout=900))
    if not m:
        raise RuntimeError("could not parse device md5")
    return m.group(1)


HEX_LINES = 16          # 16 lines x 512 hex chars = 4096 bytes (matches nf10_dump.c)
HEX_LINE_CHARS = 512


def parse_block(text: str, blk: int) -> bytes:
    lines = [ln.rstrip("\r") for ln in text.splitlines()]
    try:
        i = lines.index(f"BLK {blk}")
    except ValueError:
        raise RuntimeError(f"block {blk}: header missing")
    if i + 1 >= len(lines) or not re.fullmatch(r"CRC [0-9a-f]{8}", lines[i + 1]):
        raise RuntimeError(f"block {blk}: CRC line missing or malformed")
    crc_want = int(lines[i + 1][4:], 16)
    try:
        end = lines.index("END", i + 2)
    except ValueError:
        raise RuntimeError(f"block {blk}: END missing (truncated output)")
    hex_lines = lines[i + 2:end]
    if len(hex_lines) != HEX_LINES or any(len(h) != HEX_LINE_CHARS for h in hex_lines):
        raise RuntimeError(f"block {blk}: expected {HEX_LINES} lines of {HEX_LINE_CHARS} hex chars, "
                           f"got {len(hex_lines)} lines")
    if not all(re.fullmatch(r"[0-9a-f]+", h) for h in hex_lines):
        raise RuntimeError(f"block {blk}: non-hex data")
    data = bytes.fromhex("".join(hex_lines))
    if len(data) != BLK:
        raise RuntimeError(f"block {blk}: wrong length {len(data)}")
    if zlib.crc32(data) != crc_want:
        raise RuntimeError(f"block {blk}: CRC mismatch")
    return data


def run_block(sh, blk: int) -> bytes:
    cmd = f"{REMOTE} {blk}"
    assert_camera_cmd(cmd)
    return parse_block(sh(cmd, timeout=60), blk)


def upload_helper(sh, elf: bytes) -> None:
    local_md5 = hashlib.md5(elf).hexdigest()
    for cmd in upload_plan(elf):
        out = sh(cmd, timeout=60)
        if cmd.startswith("/bin/busybox md5sum"):
            m = _MD5_RE.search(out)
            if not m or m.group(1) != local_md5:
                raise RuntimeError(f"uploaded helper md5 mismatch: {out!r}")


def backup(sh, out_dir: Path, dev_blocks: int = DEV_BLOCKS, dev: str = DEV, stamp: str | None = None) -> Path:
    stamp = stamp or datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    md5_before = device_md5(sh, dev)
    buf = bytearray()
    for n in range(dev_blocks):
        buf += run_block(sh, n)
    md5_after = device_md5(sh, dev)
    if md5_before != md5_after:
        raise RuntimeError("device changed during the read (md5 before != after): not a consistent backup")
    md5_dump = hashlib.md5(bytes(buf)).hexdigest()
    if md5_dump != md5_before:
        raise RuntimeError("assembled dump md5 != device md5")
    out_dir.mkdir(parents=True, exist_ok=True)
    out = out_dir / f"nflasha10_live_{stamp}.bin"
    out.write_bytes(bytes(buf))
    meta = {
        "status": "BACKUP ONLY. Read-only. Not a flash approval. A write still needs its own approval and the CLAUDE.md steps.",
        "device": dev,
        "bytes": len(buf),
        "sha256": hashlib.sha256(bytes(buf)).hexdigest(),
        "md5": md5_dump,
        "device_md5_before": md5_before,
        "device_md5_after": md5_after,
        "blocks": dev_blocks,
        "block_size": BLK,
        "helper": "nf10_dump (uploaded to /tmp_bt, RAM)",
        "stamp": stamp,
    }
    (out_dir / f"nflasha10_live_{stamp}.json").write_text(
        json.dumps(meta, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["build", "plan", "live"])
    ap.add_argument("--out", default=str(HERE.parents[1] / "build" / "camera_dump"))
    ap.add_argument("--approved-camera-upload", action="store_true")
    args = ap.parse_args(argv)
    out_dir = Path(args.out)
    if args.cmd == "build":
        elf = build_helper(out_dir).read_bytes()
        print(f"[ok] helper {len(elf)} B sha256={hashlib.sha256(elf).hexdigest()}")
        return 0
    if args.cmd == "plan":
        elf = build_helper(out_dir).read_bytes()
        cmds = upload_plan(elf)
        print(f"[ok] {len(cmds)} upload commands, every one passes the allow-list (no camera contacted)")
        return 0
    if not args.approved_camera_upload:
        print("[refused] live mode needs --approved-camera-upload (explicit user approval). Nothing sent.")
        return 3
    out = live_backup(out_dir)
    print(f"[ok] backup written: {out}")
    return 0


def live_backup(out_dir: Path) -> Path:
    """Upload the helper to /tmp_bt (RAM), read one block as a test, then read all blocks. Read-only on flash."""
    sys.path.insert(0, str(HERE.parents[1] / "tools"))
    import a7r3_addon_console as con  # the repo's own service-mode session (same as recon)

    driver_ctx, _, sh = con.open_service_session(force=False)
    try:
        elf = build_helper(out_dir / "helper").read_bytes()
        print(f"[*] helper {len(elf)} B, uploading to {REMOTE} (tmpfs)")
        upload_helper(sh, elf)
        print("[*] single-block test (block 0)")
        run_block(sh, 0)
        print(f"[*] full read: {DEV_BLOCKS} blocks x {BLK} B from {DEV} (O_RDONLY)")
        return backup(sh, out_dir, dev_blocks=DEV_BLOCKS)
    finally:
        try:
            cmd = f"/bin/busybox rm -f {REMOTE}"
            assert_camera_cmd(cmd)
            sh(cmd, timeout=30)
            print(f"[*] removed {REMOTE}")
        finally:
            driver_ctx.__exit__(None, None, None)


if __name__ == "__main__":
    sys.exit(main())
