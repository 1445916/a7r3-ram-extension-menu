#!/usr/bin/env python3
"""Fallback cross-build for demo_native_tab7_ram.so using a portable Zig toolchain.

`tools/build_addon.py` is the official builder: it needs LLVM >= 16
(clang / ld.lld / llvm-readelf) plus `firmware/lib/{libc,libdl,libpthread}-2.11.2.so`.
When neither is available (fresh clone, no SDK extraction, Windows host), this
script produces the same plugin with zig's bundled clang + lld:

  * the import libraries are synthesized as stub shared objects that only carry
    the target SONAMEs and the exact undefined symbols this module needs, so
    DT_NEEDED resolves against the libraries already loaded inside im.elf;
  * zig always links its compiler_rt and always emits DT_RELCOUNT, which the old
    glibc 2.11.2 on the camera must not see for a non-prelinked module, so the
    tag is removed from the finished file;
  * integer auto-vectorization is disabled: the stock build (clang -O2, soft
    float) contains no NEON/VFP instructions and the camera process should not
    depend on the FPU state of the kernel either.

Usage:
  python tools/build_addon_zig.py [--zig PATH] [--out build/demo_native_tab7_ram.so]
"""
from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

SDK = Path(__file__).resolve().parent.parent          # dst-menu/
BUILD = SDK / "build"
OBJ = BUILD / "obj-arm-zig"
STUBS = BUILD / "stubs-zig"

CORE = SDK / "src" / "core"
MODULES = SDK / "src" / "modules"
ENTRIES = SDK / "src" / "entries"

SRCS = [
    CORE / "a7r3_sys.c",
    CORE / "a7r3_mem.c",
    CORE / "a7r3_fb.c",
    CORE / "a7r3_draw.c",
    CORE / "a7r3_input.c",
    MODULES / "a7r3_dual_hud.c",
    MODULES / "a7r3_pb_focus.c",
    MODULES / "a7r3_pb_pinch_core.c",
    MODULES / "a7r3_pb_pinch.c",
    MODULES / "a7r3_shutter_sfx.c",
    MODULES / "a7r3_menu_touch.c",
    MODULES / "a7r3_native_tab7.c",
    MODULES / "a7r3_wifi_band.c",
    MODULES / "a7r3_wifi_cfg.c",
    ENTRIES / "demo_native_tab7.c",
]

# Same language/hardening profile as build_addon.py, minus what zig cc maps
# differently (no -Wl,-z,nocombreloc / --exclude-libs / -march=armv7-a).
CFLAGS = [
    "-target", "arm-linux-gnueabi",
    # `-neon` is essential, not cosmetic: plain `-mcpu=cortex_a9` lets LLVM use
    # Advanced SIMD for struct copies, and the camera process never enables the
    # VFP/NEON unit, so a single `vld1/vst1` raises SIGILL and the body reboots.
    # `-fno-vectorize` does not cover this: the instructions come from the
    # inline memcpy/memset lowering, not from the loop vectorizer.
    "-mcpu=cortex_a9-neon",
    "-mfpu=none",
    "-mfloat-abi=soft",
    "-mno-implicit-float",
    "-fPIC",
    "-O2",
    "-nostdlib",
    "-ffreestanding",
    "-fno-builtin",
    "-fno-exceptions",
    "-fno-unwind-tables",
    "-fno-asynchronous-unwind-tables",
    "-fno-vectorize",
    "-fno-slp-vectorize",
    "-fvisibility=hidden",
    "-ffunction-sections",
    "-fdata-sections",
    f"-I{SDK / 'src'}",
    f"-I{CORE}",
    f"-I{MODULES}",
    "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
]

DT_RELCOUNT = 0x6FFFFFFA

# Same lookup as tools/build_addon.py: the real firmware runtime, when the SDK
# has been extracted. Linking against the real libs (instead of synthesized
# SONAME stubs) gives the plugin the versioned references the stock build has
# (`pthread_create@GLIBC_2.4`, .gnu.version/_r), which is what the camera's
# ld-2.11.2 expects to see on an un-prelinked module.
LIBS = SDK / "firmware" / "lib"
REAL_LIBS = ["libc-2.11.2.so", "libpthread-2.11.2.so", "libdl-2.11.2.so"]


def find_zig(explicit: str | None) -> Path:
    for cand in (explicit, os.environ.get("ZIG")):
        if cand:
            p = Path(cand)
            if p.is_file():
                return p
            found = shutil.which(cand)
            if found:
                return Path(found)
    for cand in ("zig", "zig.exe"):
        found = shutil.which(cand)
        if found:
            return Path(found)
    for rel in ("../.tools/zig-0.13.0/ziglang/zig.exe", ".tools/zig-0.13.0/ziglang/zig.exe"):
        p = (SDK / rel).resolve()
        if p.is_file():
            return p
    raise SystemExit("找不到 zig，请用 --zig 指定 zig 可执行文件或把 zig 加入 PATH。")


def run(cmd: list) -> None:
    res = subprocess.run([str(c) for c in cmd], text=True)
    if res.returncode != 0:
        raise SystemExit(res.returncode)


def elf_info(path: Path):
    """Return (e_type, e_machine, needed, exported, und) for an ELF32 LE file."""
    data = path.read_bytes()
    assert data[:4] == b"\x7fELF" and data[4] == 1 and data[5] == 1, "expect ELF32 LE"
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    (e_shoff,) = struct.unpack_from("<I", data, 32)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 46)
    shdrs = []
    for i in range(e_shnum):
        f = struct.unpack_from("<IIIIIIIIII", data, e_shoff + i * e_shentsize)
        shdrs.append({"name": f[0], "type": f[1], "offset": f[4], "size": f[5]})
    shstr = shdrs[e_shstrndx]
    shstrtab = data[shstr["offset"]:shstr["offset"] + shstr["size"]]

    def sname(off: int) -> str:
        return shstrtab[off:shstrtab.find(b"\x00", off)].decode("latin-1")

    def sec(name: str):
        return next((s for s in shdrs if sname(s["name"]) == name), None)

    dynstr_sec = sec(".dynstr")
    dynstr = data[dynstr_sec["offset"]:dynstr_sec["offset"] + dynstr_sec["size"]]

    def dstr(off: int) -> str:
        return dynstr[off:dynstr.find(b"\x00", off)].decode("latin-1")

    needed, exported, und = [], [], []
    dyn = sec(".dynamic")
    if dyn:
        for i in range(dyn["size"] // 8):
            tag, val = struct.unpack_from("<iI", data, dyn["offset"] + i * 8)
            if tag == 0:
                break
            if tag == 1:
                needed.append(dstr(val))
    symtab = sec(".dynsym")
    if symtab:
        for i in range(symtab["size"] // 16):
            off = symtab["offset"] + i * 16
            nameoff, _value, _size, _info, _other, shndx = struct.unpack_from("<IIIBBH", data, off)
            nm = dstr(nameoff) if nameoff else ""
            if not nm:
                continue
            (und if shndx == 0 else exported).append(nm)
    return e_type, e_machine, needed, exported, und


def drop_dynamic_tag(path: Path, tag: int) -> bool:
    """Shift the remaining .dynamic entries left, keeping one NULL terminator."""
    data = bytearray(path.read_bytes())
    (e_shoff,) = struct.unpack_from("<I", data, 32)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 46)
    shdrs = []
    for i in range(e_shnum):
        f = struct.unpack_from("<IIIIIIIIII", data, e_shoff + i * e_shentsize)
        shdrs.append({"name": f[0], "type": f[1], "offset": f[4], "size": f[5]})
    shstr = shdrs[e_shstrndx]
    stab = bytes(data[shstr["offset"]:shstr["offset"] + shstr["size"]])
    nm = lambda o: stab[o:stab.find(b"\x00", o)].decode("latin-1")  # noqa: E731
    dyn = next(s for s in shdrs if s["type"] == 6 and nm(s["name"]) == ".dynamic")
    entries = [struct.unpack_from("<iI", data, dyn["offset"] + i * 8)
               for i in range(dyn["size"] // 8)]
    while entries and entries[-1][0] == 0:
        entries.pop()
    idx = next((i for i, (t, _v) in enumerate(entries) if t == tag), None)
    if idx is None:
        return False
    del entries[idx]
    entries.append((0, 0))
    for i, (t, v) in enumerate(entries):
        struct.pack_into("<iI", data, dyn["offset"] + i * 8, t, v)
    path.write_bytes(data)
    return True


def build_import_stubs(zig: Path, und: list) -> list:
    libc_syms = [n for n in und if not n.startswith(("pthread_", "dl"))]
    pthread_syms = [n for n in und if n.startswith("pthread_")]
    dl_syms = [n for n in und if n.startswith("dl")]
    plan = [("libc.so.6", libc_syms, "stub_libc.c"),
            ("libpthread.so.0", pthread_syms, "stub_pthread.c"),
            ("libdl.so.2", dl_syms, "stub_dl.c")]
    STUBS.mkdir(parents=True, exist_ok=True)
    out = []
    for soname, syms, fname in plan:
        src = STUBS / fname
        lines = ["/* synthesized import stub: resolves against the camera runtime */"]
        for nm in syms:
            lines += [f"void {nm}(void);", f"void {nm}(void) {{ }}"]
        if not syms:
            lines.append("void stub_placeholder(void) { }")
        src.write_text("\n".join(lines) + "\n", encoding="utf-8")
        so = STUBS / soname
        run([zig, "cc", *CFLAGS, "-shared", f"-Wl,-soname,{soname}", "-o", so, src])
        out.append(so)
    return out


def count_simd_words(path: Path) -> int:
    """Count VFP/Advanced-SIMD instructions in every executable section.

    Encodings: 0xED/0xEE = VFP load-store + data processing, 0xF2/0xF3 =
    SIMD data processing, 0xF4 = SIMD load/store. 0xEF is `svc`, not SIMD.
    """
    data = path.read_bytes()
    (e_shoff,) = struct.unpack_from("<I", data, 32)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 46)

    def shdr(i):
        return struct.unpack_from("<IIIIIIIIII", data, e_shoff + i * e_shentsize)

    hits = 0
    for i in range(e_shnum):
        name, _type, flags, _addr, off, size = shdr(i)[:6]
        if not (flags & 0x4) or size < 4:
            continue
        for k in range(size // 4):
            if struct.unpack_from("<I", data, off + k * 4)[0] >> 24 in (0xED, 0xEE, 0xF2, 0xF3, 0xF4):
                hits += 1
    return hits


def main() -> int:
    ap = argparse.ArgumentParser(description="zig-based fallback build of the RAM addon")
    ap.add_argument("--zig", default=None, help="path to zig(.exe)")
    ap.add_argument("--out", type=Path, default=BUILD / "demo_native_tab7_ram.so")
    args = ap.parse_args()

    zig = find_zig(args.zig)
    OBJ.mkdir(parents=True, exist_ok=True)
    BUILD.mkdir(parents=True, exist_ok=True)
    os.environ.setdefault("ZIG_GLOBAL_CACHE_DIR", str(BUILD / "zig-cache" / "global"))
    os.environ.setdefault("ZIG_LOCAL_CACHE_DIR", str(BUILD / "zig-cache" / "local"))
    (BUILD / "hide.map").write_text("{ local: *; };\n", encoding="utf-8")
    ldflags = [
        "-shared",
        "-Wl,-z,now",
        "-Wl,-Bsymbolic",
        "-Wl,--no-undefined-version",
        "-Wl,--gc-sections",
        "-Wl,-s",
        f"-Wl,--version-script={BUILD / 'hide.map'}",
    ]

    print(f"[*] zig: {zig}")
    objs = []
    for src in SRCS:
        obj = OBJ / (src.stem + ".o")
        run([zig, "cc", *CFLAGS, "-c", src, "-o", obj])
        objs.append(obj)

    tmp = BUILD / "demo_native_tab7_ram_nolink.so"
    run([zig, "cc", *CFLAGS, *ldflags, "-o", tmp, *objs])
    _, _, _, _, und = elf_info(tmp)
    print(f"[*] undefined symbols: {sorted(und)}")

    have_real = all((LIBS / n).is_file() for n in REAL_LIBS)
    if have_real:
        print(f"[*] linking against firmware runtime {LIBS}")
        libs = ["-L", str(LIBS), "-l:libc-2.11.2.so",
                "-l:libpthread-2.11.2.so", "-l:libdl-2.11.2.so"]
        extra = libs
    else:
        print("[*] firmware/lib not found, falling back to synthesized SONAME stubs")
        extra = build_import_stubs(zig, und)
    out = args.out
    out.parent.mkdir(parents=True, exist_ok=True)
    run([zig, "cc", *CFLAGS, *ldflags, "-o", out, *objs, *extra])
    drop_dynamic_tag(out, DT_RELCOUNT)

    e_type, e_machine, needed, exported, und = elf_info(out)
    data = out.read_bytes()
    simd = count_simd_words(out)
    # Symbols the firmware runtime itself provides are legitimate imports.
    allowed_und = ({"pthread_create", "pthread_mutex_trylock", "pthread_mutex_unlock",
                    "malloc", "free", "memset", "memmove", "memcpy", "memcmp",
                    "system", "popen", "pclose"}
                   if have_real else {"pthread_create"})
    ok = (e_type == 3 and e_machine == 40 and "libc.so.6" in needed
          and "libpthread.so.0" in needed and not exported and simd == 0
          and not [n for n in und if n not in allowed_und])
    print(f"[+] {out} ({len(data)} bytes) sha256={hashlib.sha256(data).hexdigest()}")
    print(f"    e_type={e_type} e_machine={e_machine} NEEDED={needed}")
    print(f"    exported={exported} UND={sorted(und)}")
    print(f"    vfp/simd words in exec sections: {simd}")
    print("[+] ELF check:", "OK" if ok else "FAILED")
    return 0 if ok else 4


def und_other(und: list) -> list:
    return [n for n in und if n != "pthread_create"]


if __name__ == "__main__":
    raise SystemExit(main())
