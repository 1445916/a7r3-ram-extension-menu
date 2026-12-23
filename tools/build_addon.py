#!/usr/bin/env python3
"""Build a freestanding ARMv7-A pure-RAM A7R3 overlay add-on shared library."""
import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
SDK_DIR = TOOLS_DIR.parent
SRC_DIR = SDK_DIR / "src"
BUILD_DIR = SDK_DIR / "build"
CORE_DIR = SRC_DIR / "core"
MODULES_DIR = SRC_DIR / "modules"
ENTRIES_DIR = SRC_DIR / "entries"
LEGACY_DIR = SRC_DIR / "legacy"  # paused MD3 line (v1.0-md3); not built by default
MANIFEST_PATH = TOOLS_DIR / "features_manifest.json"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))
from env_config import load_local_env  # noqa: E402

load_local_env(SDK_DIR)

# Core SDK layer: system calls, framebuffer, drawing, MD3 widgets, input hooks.
CORE_SRCS = [
    CORE_DIR / "a7r3_sys.c",
    CORE_DIR / "a7r3_fb.c",
    CORE_DIR / "a7r3_draw.c",
    CORE_DIR / "a7r3_input.c",
]

# Feature modules layer: each one installs/removes its own hooks symmetrically.
MODULE_SRCS = [
    MODULES_DIR / "a7r3_dual_hud.c",
    MODULES_DIR / "a7r3_pb_focus.c",
    MODULES_DIR / "a7r3_pb_wave.c",
    MODULES_DIR / "a7r3_lv_wave.c",
    MODULES_DIR / "a7r3_audio_pos.c",
    MODULES_DIR / "a7r3_disp_state.c",
    MODULES_DIR / "a7r3_radial_menu.c",
    MODULES_DIR / "a7r3_ai_bridge.c",
    MODULES_DIR / "a7r3_shutter_sfx.c",
    MODULES_DIR / "a7r3_menu_touch.c",
    MODULES_DIR / "a7r3_gesture.c",
    MODULES_DIR / "a7r3_frame_mask.c",
    MODULES_DIR / "a7r3_kmod.c",
    MODULES_DIR / "a7r3_lut.c",
    MODULES_DIR / "a7r3_lut_view.c",
    MODULES_DIR / "a7r3_bulb14.c",
    MODULES_DIR / "a7r3_aspect43.c",
    MODULES_DIR / "a7r3_staple_track.c",
    MODULES_DIR / "a7r3_wifi5g.c",
    MODULES_DIR / "a7r3_focus_bracket.c",
    MODULES_DIR / "a7r3_focus_bracket_view.c",
    MODULES_DIR / "a7r3_video_mod.c",
    MODULES_DIR / "a7r3_hevc_mux.c",
    MODULES_DIR / "a7r3_display_cal.c",
    MODULES_DIR / "a7r3_long_exp.c",
    MODULES_DIR / "a7r3_perf_fix.c",
    MODULES_DIR / "a7r3_rear_lcd60.c",
    MODULES_DIR / "a7r3_ev_dial.c",
    MODULES_DIR / "a7r3_sw_jpeg.c",
    MODULES_DIR / "a7r3_double_exp.c",
    MODULES_DIR / "a7r3_liro.c",
    MODULES_DIR / "a7r3_config.c",
    MODULES_DIR / "a7r3_native_tab7.c",
]

SDK_SRCS = [*CORE_SRCS, *MODULE_SRCS]

# Archived MD3 line: only linked when the entry file itself lives in src/legacy/.
LEGACY_SRCS = [
    LEGACY_DIR / "a7r3_md3.c",
    LEGACY_DIR / "a7r3_entry_cert.c",
]


def resolve_llvm_bin(cli_val: Path | None) -> Path | None:
    if cli_val is not None:
        return cli_val
    if env_val := os.environ.get("A7R3_LLVM_BIN", "").strip():
        return Path(env_val)
    if lld_in_path := shutil.which("ld.lld"):
        cand = Path(lld_in_path).resolve().parent
        if (cand / "clang").exists() or (cand / "clang.exe").exists():
            return cand
    if sys.platform == "win32":
        for win_dir in (Path(r"C:\Program Files\LLVM\bin"), Path(r"C:\Program Files (x86)\LLVM\bin")):
            if (win_dir / "clang.exe").is_file() and (win_dir / "ld.lld.exe").is_file():
                return win_dir
    for brew_dir in (Path("/opt/homebrew/opt/llvm/bin"), Path("/usr/local/opt/llvm/bin")):
        if (brew_dir / "clang").is_file() and (brew_dir / "ld.lld").is_file():
            return brew_dir
    if clang_in_path := shutil.which("clang"):
        return Path(clang_in_path).resolve().parent
    return None


def resolve_fw_lib_dir(cli_val: Path | None) -> Path | None:
    if cli_val is not None:
        return cli_val
    if env_val := os.environ.get("A7R3_FW_LIB_DIR", "").strip():
        return Path(env_val)
    for local_cand in (SDK_DIR / "firmware" / "lib", SDK_DIR / "extraction" / "files" / "lib"):
        if (
            (local_cand / "libc-2.11.2.so").is_file()
            and (local_cand / "libdl-2.11.2.so").is_file()
            and (local_cand / "libpthread-2.11.2.so").is_file()
        ):
            return local_cand
    return None


def tool_exe(llvm_bin: Path, base_name: str) -> Path:
    exe = llvm_bin / f"{base_name}.exe"
    return exe if exe.exists() else llvm_bin / base_name


def exported_symbols(readelf: Path, so_path: Path) -> set[str]:
    out = subprocess.check_output(
        [str(readelf), "--dyn-syms", "-W", str(so_path)],
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    syms: set[str] = set()
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 8 and parts[6] != "UND" and parts[0].rstrip(":").isdigit():
            syms.add(parts[-1].split("@", 1)[0])
    return syms


def ensure_generated_labels(src_path: Path) -> int:
    labels_h = SRC_DIR / "md3_demo_labels.h"
    if labels_h.exists():
        return 0
    try:
        src_text = src_path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return 0
    if "md3_demo_labels.h" not in src_text:
        return 0
    gen_script = TOOLS_DIR / "gen_md3_assets.py"
    if not gen_script.is_file():
        print(f"[!] Missing {labels_h} and generator {gen_script}", file=sys.stderr)
        return 1
    print("[*] md3_demo_labels.h not found locally; generating from system CJK fonts...")
    res = subprocess.run([sys.executable, str(gen_script)], text=True)
    return res.returncode


def ensure_dual_hud_payload(fw_lib_dir: Path | None) -> None:
    """Auto-generate gitignored src/a7r3_dual_hud_payload.local.h if viewStlrec.uxc is nearby."""
    payload_h = SRC_DIR / "a7r3_dual_hud_payload.local.h"
    if payload_h.is_file():
        return
    try:
        from gen_dual_hud_payload import find_local_uxc, generate_local_header
    except Exception:
        return
    uxc_path = find_local_uxc(fw_lib_dir=fw_lib_dir)
    if uxc_path is not None:
        try:
            generate_local_header(uxc_path.read_bytes(), out_path=payload_h)
            print(f"[+] Auto-generated local {payload_h.name} from {uxc_path}")
            return
        except Exception as exc:
            print(f"[!] Warning: failed to generate {payload_h.name} from {uxc_path}: {exc}")
    print(
        "[*] Info: src/a7r3_dual_hud_payload.local.h not present and viewStlrec.uxc not found locally; "
        "Dual-HUD toggle will be grayed out (pass-through). Run `python tools/gen_dual_hud_payload.py "
        "--from-camera` (or `--uxc <viewStlrec.uxc>`) to enable."
    )


def load_manifest(path: Path = MANIFEST_PATH) -> dict:
    with path.open("r", encoding="utf-8") as fh:
        data = json.load(fh)
    if data.get("schema_version") != 1:
        raise ValueError(f"Unsupported manifest schema_version in {path}: {data.get('schema_version')}")
    return data


def resolve_features(
    manifest: dict,
    requested: list[str],
) -> tuple[list[str], list[str], list[str]]:
    """Expand transitive `requires` dependencies in manifest order.

    Returns (enabled_ids, auto_added_ids, disabled_ids).
    """
    feat_map = {f["id"]: f for f in manifest["features"]}
    unknown = [fid for fid in requested if fid not in feat_map]
    if unknown:
        valid = ", ".join(feat_map.keys())
        raise ValueError(f"Unknown feature id(s): {', '.join(unknown)}. Valid IDs: {valid}")

    req_set = set(requested)
    selected = set(requested)
    stack = list(requested)
    while stack:
        fid = stack.pop()
        for dep in feat_map[fid].get("requires", []):
            if dep not in feat_map:
                raise ValueError(f"Manifest error: feature '{fid}' requires unknown '{dep}'")
            if dep not in selected:
                selected.add(dep)
                stack.append(dep)

    enabled = [f["id"] for f in manifest["features"] if f["id"] in selected]
    auto_added = [fid for fid in enabled if fid not in req_set]
    disabled = [f["id"] for f in manifest["features"] if f["id"] not in selected]
    return enabled, auto_added, disabled


def print_feature_list(manifest: dict) -> None:
    print(f"Manifest: {MANIFEST_PATH}")
    print("\nProfiles:")
    for pname, pids in manifest.get("profiles", {}).items():
        print(f"  {pname:<8} ({len(pids):>2} requested): {', '.join(pids)}")
    print("\nFeatures:")
    print(f"  {'ID':<16} {'CAT':<5} {'BSS~KB':>6} {'KMOD':<4} {'REQUIRES':<28} NAME")
    print("  " + "-" * 92)
    for f in manifest["features"]:
        reqs = ",".join(f.get("requires", [])) or "-"
        kmod = "yes" if f.get("requires_kmod") else "no"
        print(
            f"  {f['id']:<16} {f['category']:<5} {f.get('bss_est_kb', 0):>6} "
            f"{kmod:<4} {reqs:<28} {f['name_zh']}"
        )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument(
        "--src",
        type=Path,
        default=ENTRIES_DIR / "demo_native_tab7.c",
        help="Add-on entry C file (default: src/entries/demo_native_tab7.c)",
    )
    ap.add_argument(
        "--out",
        type=Path,
        default=BUILD_DIR / "demo_native_tab7_ram.so",
        help="Output .so path (default: build/demo_native_tab7_ram.so)",
    )
    ap.add_argument(
        "--llvm-bin",
        type=Path,
        default=None,
        help="Path to LLVM bin directory (or set A7R3_LLVM_BIN / .env.local)",
    )
    ap.add_argument(
        "--fw-lib-dir",
        type=Path,
        default=None,
        help="Path to locally extracted A7R3 v3.10 /lib directory (or set A7R3_FW_LIB_DIR / .env.local)",
    )
    ap.add_argument(
        "--list-features",
        action="store_true",
        help="List all selectable features, dependencies, and profiles from tools/features_manifest.json",
    )
    feat_grp = ap.add_mutually_exclusive_group()
    feat_grp.add_argument(
        "--profile",
        type=str,
        default=None,
        help="Feature profile from tools/features_manifest.json (default: full)",
    )
    feat_grp.add_argument(
        "--features",
        type=str,
        default=None,
        help="Comma-separated feature IDs to enable (dependencies auto-resolved)",
    )
    args = ap.parse_args()

    manifest = load_manifest()
    if args.list_features:
        print_feature_list(manifest)
        return 0

    llvm_bin = resolve_llvm_bin(args.llvm_bin)
    fw_lib_dir = resolve_fw_lib_dir(args.fw_lib_dir)

    if llvm_bin is None:
        print(
            "[!] LLVM toolchain not found. Set A7R3_LLVM_BIN in .env.local or pass --llvm-bin.",
            file=sys.stderr,
        )
        return 1
    if fw_lib_dir is None:
        print(
            "[!] Firmware /lib directory not configured.\n"
            "    Run `python tools/a7r3_addon_console.py init-camera` with camera connected,\n"
            "    or set A7R3_FW_LIB_DIR in .env.local (or pass --fw-lib-dir).",
            file=sys.stderr,
        )
        return 1

    src_path = args.src
    if not src_path.exists():
        for cand_dir in (ENTRIES_DIR, LEGACY_DIR):
            if (cand_dir / src_path.name).is_file():
                old_path = src_path
                src_path = cand_dir / src_path.name
                print(f"[*] Note: resolved entry path {old_path} -> {src_path}")
                break

    is_legacy = src_path.resolve().parent == LEGACY_DIR.resolve()
    feat_defines: list[str] = []
    if is_legacy:
        build_srcs = [*SDK_SRCS, *LEGACY_SRCS]
        print("[!] Warning: building archived MD3 entry from src/legacy/ (paused, not maintained).")
    else:
        feat_map = {f["id"]: f for f in manifest["features"]}
        profiles = manifest.get("profiles", {})
        if args.features is not None:
            requested = [tok.strip() for tok in args.features.split(",") if tok.strip()]
            mode_label = "custom"
        else:
            prof_name = args.profile or "full"
            if prof_name not in profiles:
                print(
                    f"[!] Unknown profile '{prof_name}'. Available: {', '.join(profiles.keys())}",
                    file=sys.stderr,
                )
                return 1
            requested = list(profiles[prof_name])
            mode_label = f"profile:{prof_name}"

        try:
            enabled_ids, auto_added_ids, disabled_ids = resolve_features(manifest, requested)
        except ValueError as exc:
            print(f"[!] {exc}", file=sys.stderr)
            return 1

        build_srcs = [SDK_DIR / p for p in manifest["core_sources"]]
        seen_src = {p.resolve() for p in build_srcs}
        need_kmod = False
        bss_est_kb = 0
        for fid in enabled_ids:
            fentry = feat_map[fid]
            need_kmod = need_kmod or bool(fentry.get("requires_kmod", False))
            bss_est_kb += int(fentry.get("bss_est_kb", 0))
            for rel in fentry.get("sources", []):
                sp = SDK_DIR / rel
                if sp.resolve() not in seen_src:
                    seen_src.add(sp.resolve())
                    build_srcs.append(sp)
            feat_defines.append(f"-D{fentry['macro']}=1")
        for fid in disabled_ids:
            feat_defines.append(f"-D{feat_map[fid]['macro']}=0")

        print(
            f"[*] Feature set ({mode_label}): {len(enabled_ids)}/{len(manifest['features'])} enabled "
            f"(~{bss_est_kb} KB est. feature .bss, requires_kmod={'yes' if need_kmod else 'no'})"
        )
        print(f"    enabled:    {', '.join(enabled_ids) if enabled_ids else '(none)'}")
        if auto_added_ids:
            print(f"    auto-added: {', '.join(auto_added_ids)}")
        if disabled_ids:
            print(f"    disabled:   {', '.join(disabled_ids)}")

    clang = tool_exe(llvm_bin, "clang")
    lld = tool_exe(llvm_bin, "ld.lld")
    readelf = tool_exe(llvm_bin, "llvm-readelf")

    libc_so = fw_lib_dir / "libc-2.11.2.so"
    libdl_so = fw_lib_dir / "libdl-2.11.2.so"
    libpthread_so = fw_lib_dir / "libpthread-2.11.2.so"

    for p in (clang, lld, readelf, libc_so, libdl_so, libpthread_so, src_path, *build_srcs):
        if not p.exists():
            print(f"[!] Missing required file: {p}", file=sys.stderr)
            print(
                "[!] Copy .env.example to .env.local (or export A7R3_LLVM_BIN / A7R3_FW_LIB_DIR). "
                "See docs/TOOLS_AND_BUILD.md.",
                file=sys.stderr,
            )
            return 1

    rc_gen = ensure_generated_labels(src_path)
    if rc_gen != 0:
        return rc_gen

    args.out.parent.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(clang),
        "--target=arm-linux-gnueabi",
        "-march=armv7-a",
        "-mfloat-abi=soft",
        "-shared",
        "-fPIC",
        "-O2",
        # `-fuse-ld=<path>` is deprecated since clang 12 and fails under -Werror (-Wfuse-ld-path).
        f"--ld-path={lld}",
        "-nostdlib",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-unwind-tables",
        "-fno-asynchronous-unwind-tables",
        "-fvisibility=hidden",
        f"-I{SRC_DIR}",
        f"-I{CORE_DIR}",
        f"-I{MODULES_DIR}",
        *([f"-I{LEGACY_DIR}"] if is_legacy else []),
        *feat_defines,
        "-Wall",
        "-Wextra",
        "-Werror",
        "-Wno-unused-parameter",
        "-Wl,-z,now",
        "-Wl,-Bsymbolic",
        "-Wl,-z,nocombreloc",
        f"-L{fw_lib_dir}",
        "-Wl,--no-as-needed",
        "-l:libc-2.11.2.so",
        "-l:libdl-2.11.2.so",
        "-l:libpthread-2.11.2.so",
        "-o",
        str(args.out),
        *[str(s) for s in build_srcs],
        str(src_path),
    ]
    print("[*] Compiling:", " ".join(cmd))
    res = subprocess.run(cmd, text=True)
    if res.returncode != 0:
        return res.returncode

    print(f"[+] Built {args.out} ({args.out.stat().st_size} bytes)")
    llvm_size = tool_exe(llvm_bin, "llvm-size")
    if llvm_size.exists():
        size_out = subprocess.check_output([str(llvm_size), str(args.out)], text=True).strip()
        for line in size_out.splitlines():
            print(f"    {line}")

    dyn_out = subprocess.check_output([str(readelf), "-d", str(args.out)], text=True)
    needed = [l.strip() for l in dyn_out.splitlines() if "NEEDED" in l]
    print("[*] DT_NEEDED:")
    for n in needed:
        print("   ", n)
    if not any("libc.so.6" in n for n in needed) or not any("libpthread.so.0" in n for n in needed):
        print("[!] ERROR: missing libc.so.6 or libpthread.so.0 in DT_NEEDED", file=sys.stderr)
        return 2
    if "(RELCOUNT)" in dyn_out:
        print("[!] ERROR: DT_RELCOUNT emitted (breaks glibc 2.11.2 ld.so BIND_NOW)", file=sys.stderr)
        return 2

    sym_out = subprocess.check_output([str(readelf), "--dyn-syms", "-W", str(args.out)], text=True)
    und: list[tuple[str, str]] = []
    for line in sym_out.splitlines():
        parts = line.split()
        if len(parts) >= 8 and parts[6] == "UND" and parts[0].rstrip(":").isdigit():
            name = parts[-1].split("@", 1)[0]
            if name:
                und.append((parts[4], name))

    allowed = (
        exported_symbols(readelf, libc_so)
        | exported_symbols(readelf, libdl_so)
        | exported_symbols(readelf, libpthread_so)
    )
    print(f"[*] Undefined symbols ({len(und)}):")
    bad = []
    for bind, name in und:
        ok = name in allowed
        mark = "OK" if ok else "MISSING"
        print(f"    {bind:<6} {name:<24} [{mark}]")
        if not ok:
            bad.append((bind, name))

    if bad:
        print(f"[!] ERROR: unresolved symbols: {bad}", file=sys.stderr)
        return 3

    print("[+] ELF verification passed: zero unresolved external symbols!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
