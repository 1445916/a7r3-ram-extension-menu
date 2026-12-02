#!/usr/bin/env python3
"""Host-side syntax check for the portable parts of the add-on.

The target firmware is 32-bit ARM and the real build cross-compiles with
clang + ld.lld, but this repository also has to stay reviewable on a plain
Windows/Linux host without an ARM toolchain. This script copies the freestanding
sources into build/hostcheck (never touching src/), replaces the single inline
`dsb` barrier with a no-op, and compiles the portable translation units with a
host C compiler so obvious type/signature mistakes fail fast.

Usage:
    python tests/host/check_host_syntax.py [--cc PATH]

TCC is used when available because it needs no installation; `--cc` lets you
point at clang/gcc instead. The real cross build remains
`python tools/build_addon.py`.

`src/core/a7r3_sys.c` is intentionally skipped: it is the only file with
inline ARM syscall asm (`svc`), which no host assembler can encode.
"""

import argparse
import os
import shutil
import subprocess
import sys

FILES = [
    "src/core/a7r3_fb.c",
    "src/core/a7r3_draw.c",
    "src/core/a7r3_input.c",
    "src/modules/a7r3_dual_hud.c",
    "src/modules/a7r3_pb_focus.c",
    "src/modules/a7r3_pb_pinch_core.c",
    "src/modules/a7r3_pb_pinch.c",
    "src/modules/a7r3_shutter_sfx.c",
    "src/modules/a7r3_menu_touch.c",
    "src/modules/a7r3_native_tab7.c",
    "src/entries/demo_native_tab7.c",
]

ASM_LINE = '__asm__ volatile("dsb" ::: "memory");'
ASM_SHIM = "/* host shim: memory barrier replaced for the syntax check */"


def default_cc(root):
    candidates = [
        os.path.join(root, "..", ".tools", "tcc", "tcc", "tcc.exe"),
        os.path.join(root, "..", ".tools", "tcc", "tcc", "tcc"),
    ]
    for cand in candidates:
        if os.path.isfile(cand):
            return os.path.abspath(cand)
    for name in ("tcc", "clang", "gcc", "cc"):
        found = shutil.which(name)
        if found:
            return found
    return None


def stage(root):
    out = os.path.join(root, "build", "hostcheck")
    src_dirs = [
        ("src/core", os.path.join(out, "src", "core")),
        ("src/modules", os.path.join(out, "src", "modules")),
        ("src/entries", os.path.join(out, "src", "entries")),
    ]
    for rel, dst in src_dirs:
        shutil.rmtree(dst, ignore_errors=True)
        shutil.copytree(os.path.join(root, rel), dst)
    sys_h = os.path.join(out, "src", "core", "a7r3_sys.h")
    with open(sys_h, "r", encoding="utf-8") as fh:
        text = fh.read()
    if ASM_LINE not in text:
        print("error: dsb shim anchor not found in a7r3_sys.h", file=sys.stderr)
        return None
    with open(sys_h, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text.replace(ASM_LINE, ASM_SHIM))
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", help="host C compiler to use")
    args = parser.parse_args()

    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    cc = args.cc or default_cc(root)
    if not cc:
        print("error: no host C compiler found (pass --cc)", file=sys.stderr)
        return 2

    out = stage(root)
    if not out:
        return 2

    include = ["-I", os.path.join(out, "src", "core"), "-I", os.path.join(out, "src", "modules")]
    failures = 0
    for rel in FILES:
        path = os.path.join(out, rel)
        if not os.path.isfile(path):
            continue
        obj = path + ".o"
        cmd = [cc, "-std=c99", "-Wall", "-Wextra", "-Wno-unused-parameter",
               "-c", path, "-o", obj] + include
        print("  CC  " + rel)
        # Piped capture is blocked in some hardened sandboxes, so let the
        # compiler write straight to our stdout/stderr and only inspect the code.
        result = subprocess.run(cmd)
        if result.returncode != 0:
            failures += 1
    if failures:
        print("host syntax check: %d file(s) failed" % failures, file=sys.stderr)
        return 1
    print("host syntax check: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
