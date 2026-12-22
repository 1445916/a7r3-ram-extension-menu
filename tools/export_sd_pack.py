#!/usr/bin/env python3
"""Export SD-card deployment files (A7R3EXT/ + LUT/) for persistent-entry cameras.

Produces a self-contained directory (default: <repo>/sd_card) whose contents
can be copied directly to the root of an A7R3 SD card used with the flash
persistent entry (/etc/A7R3PRE.SO).
"""
from __future__ import annotations

import argparse
import hashlib
import shutil
import struct
import subprocess
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
SDK_DIR = TOOLS_DIR.parent
BUILD_DIR = SDK_DIR / "build"
PREBUILT_DIR = SDK_DIR / "prebuilt"
DEFAULT_OUT_DIR = SDK_DIR / "sd_card"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))
from env_config import load_local_env  # noqa: E402

load_local_env(SDK_DIR)

PLUGIN_MIN_BYTES = 4096
PLUGIN_MAX_BYTES = 2 * 1024 * 1024 - 1  # matches upgraded A7R3PRE.SO (2 MiB mmap cap)
LEGACY_LOADER_PLUGIN_LIMIT = 512 * 1024
KMOD_MIN_BYTES = 52
KMOD_MAX_BYTES = 65536
LUT_EXTS = {".zplook", ".zpl", ".bin"}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(65536):
            h.update(chunk)
    return h.hexdigest()


def check_arm_elf(path: Path, expected_type: int, min_sz: int, max_sz: int, label: str) -> None:
    data = path.read_bytes()
    sz = len(data)
    if sz < min_sz or sz > max_sz:
        raise ValueError(f"{label} size {sz} outside valid range [{min_sz}, {max_sz}]: {path}")
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError(f"{label} is not ELF32 little-endian: {path}")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_type != expected_type or e_machine != 40:
        raise ValueError(
            f"{label} ELF header mismatch (e_type={e_type} expected {expected_type}, "
            f"e_machine={e_machine} expected 40): {path}"
        )


def resolve_fw_lib_dir(cli_dir: Path | None) -> Path | None:
    try:
        from build_addon import resolve_fw_lib_dir as _resolve
        return _resolve(cli_dir)
    except Exception:
        return cli_dir


def run_build(fw_lib_dir: Path | None) -> None:
    cmd = [sys.executable, str(TOOLS_DIR / "build_addon.py")]
    if fw_lib_dir is not None:
        cmd.extend(["--fw-lib-dir", str(fw_lib_dir)])
    res = subprocess.run(cmd, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"build_addon.py failed with exit code {res.returncode}")


def export_dual_hud(out_path: Path, uxc_cli: Path | None, fw_lib_dir: Path | None) -> bool:
    import gen_dual_hud_payload as gdh

    build_bin = BUILD_DIR / "dual_hud_payload.bin"
    if build_bin.is_file():
        try:
            gdh.validate_runtime_bin(build_bin)
            shutil.copy2(build_bin, out_path)
            return True
        except Exception as exc:
            print(f"[!] Warning: {build_bin} invalid ({exc}); regenerating...")

    uxc_path = gdh.find_local_uxc(fw_lib_dir=fw_lib_dir, cli_uxc=uxc_cli)
    if uxc_path is None:
        print(
            "[!] Info: viewStlrec.uxc not found locally; skipped A7R3EXT/DUALHUD.BIN.\n"
            "    Pass --uxc <viewStlrec.uxc> or run gen_dual_hud_payload.py --from-camera to include it."
        )
        return False

    gdh.generate_runtime_bin(uxc_path.read_bytes(), out_path=out_path)
    gdh.validate_runtime_bin(out_path)
    return True


def export_dual_hud_v2(out_path: Path, uxc_cli: Path | None, fw_lib_dir: Path | None) -> bool:
    import gen_dual_hud_payload as gdh

    build_bin = BUILD_DIR / "dual_hud_v2_payload.bin"
    if build_bin.is_file():
        try:
            gdh.validate_runtime_v2_bin(build_bin)
            shutil.copy2(build_bin, out_path)
            return True
        except Exception as exc:
            print(f"[!] Warning: {build_bin} invalid ({exc}); regenerating...")

    uxc_path = gdh.find_local_uxc(fw_lib_dir=fw_lib_dir, cli_uxc=uxc_cli)
    if uxc_path is None:
        return False

    gdh.generate_runtime_v2_bin(uxc_path.read_bytes(), out_path=out_path)
    gdh.validate_runtime_v2_bin(out_path)
    return True


def collect_lut_files(lut_args: list[Path]) -> list[Path]:
    if not lut_args:
        default_bin = PREBUILT_DIR / "default-18.bin"
        if not default_bin.is_file():
            raise FileNotFoundError(f"Missing fallback LUT pack: {default_bin}")
        out = [default_bin]
        log_zplook = PREBUILT_DIR / "a7r3-log-rec709.zplook"
        if log_zplook.is_file():
            out.append(log_zplook)
        custom_zplook = BUILD_DIR / "custom-cubes.zplook"
        if custom_zplook.is_file():
            out.append(custom_zplook)
        return out

    selected: list[Path] = []
    seen_names: set[str] = set()
    for p in lut_args:
        if p.is_file():
            if p.suffix.lower() not in LUT_EXTS:
                raise ValueError(f"Unsupported LUT file extension: {p}")
            key = p.name.lower()
            if key not in seen_names:
                seen_names.add(key)
                selected.append(p)
        elif p.is_dir():
            for child in sorted(p.iterdir()):
                if child.is_file() and child.suffix.lower() in LUT_EXTS:
                    key = child.name.lower()
                    if key not in seen_names:
                        seen_names.add(key)
                        selected.append(child)
        else:
            raise FileNotFoundError(f"LUT path does not exist: {p}")

    if not selected:
        raise ValueError("No valid .zplook / .zpl / .bin files found in --lut paths")
    return selected


def write_readme(out_path: Path) -> None:
    text = (
        "A7R3 固化入口 SD 卡部署说明\n"
        "=============================\n\n"
        "1. 将本目录下的 A7R3EXT/ 和 LUT/ 两个文件夹完整复制到 SD 卡根目录。\n"
        "2. 目录结构示例（以相机卡1/卡2根目录为准）：\n"
        "   - A7R3EXT/PLUGIN.SO   拓展菜单主插件 (由 /etc/A7R3PRE.SO 在 EXEC 触发后加载)\n"
        "   - A7R3EXT/FL4.KO      LUT / B门14bit / 原生4:3 内核模块\n"
        "   - A7R3EXT/LUT_PRB.KO  内核符号只读安全探针\n"
        "   - A7R3EXT/DUALHUD.BIN 水平仪与直方图同显载荷（如有生成）\n"
        "   - LUT/*.zplook / .bin 滤镜风格包\n\n"
        "3. 如需使用自定义电子快门音效，请在 SD 卡根目录新建 SHUTTER_SFX/ 并放入 PCM WAV。\n"
        "4. 插入存储卡后正常开机，按机身快捷键（或对应触发键）即可加载拓展菜单，\n"
        "   屏幕中央出现 \"EXT LOADED\" 提示后按 MENU -> 第 7 大类使用。\n"
    )
    out_path.write_text(text, encoding="utf-8", newline="\n")


def main() -> int:
    ap = argparse.ArgumentParser(description="Export SD card package (A7R3EXT/ + LUT/) for A7R3 persistent entry")
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT_DIR, help=f"Output SD root dir (default: {DEFAULT_OUT_DIR})")
    ap.add_argument("--build", action="store_true", help="Re-run build_addon.py before exporting")
    ap.add_argument("--clean", action="store_true", help="Remove existing output directory contents before exporting")
    ap.add_argument("--uxc", type=Path, default=None, help="Path to A7R3 v3.10 viewStlrec.uxc for DUALHUD.BIN")
    ap.add_argument("--fw-lib-dir", type=Path, default=None, help="Path to A7R3 v3.10 /lib directory")
    ap.add_argument("--no-dual-hud", action="store_true", help="Skip generating A7R3EXT/DUALHUD.BIN")
    ap.add_argument(
        "--lut",
        type=Path,
        action="append",
        default=[],
        help="LUT pack file or directory (.zplook/.zpl/.bin) to copy into LUT/ (repeatable; defaults to prebuilt/default-18.bin)",
    )
    args = ap.parse_args()

    fw_lib_dir = resolve_fw_lib_dir(args.fw_lib_dir)
    plugin_src = BUILD_DIR / "demo_native_tab7_ram.so"
    if args.build or not plugin_src.is_file():
        print("[*] Building demo_native_tab7_ram.so...")
        run_build(fw_lib_dir)

    if not plugin_src.is_file():
        print(f"[!] Missing built plugin: {plugin_src}", file=sys.stderr)
        return 1

    fl4_src = BUILD_DIR / "a7r3_fl4.ko"
    if not fl4_src.is_file():
        fl4_src = PREBUILT_DIR / "a7r3_fl4.ko"
    probe_src = BUILD_DIR / "a7r3_lut_probe.ko"
    if not probe_src.is_file():
        probe_src = PREBUILT_DIR / "a7r3_lut_probe.ko"

    check_arm_elf(plugin_src, 3, PLUGIN_MIN_BYTES, PLUGIN_MAX_BYTES, "PLUGIN.SO")  # ET_DYN=3
    if plugin_src.stat().st_size >= LEGACY_LOADER_PLUGIN_LIMIT:
        print(
            f"[!] Note: PLUGIN.SO is {plugin_src.stat().st_size} B (>= 512 KiB). "
            "Requires the upgraded /etc/A7R3PRE.SO (2 MiB mmap cap, sha256 4fc6e427...); "
            "legacy 512 KiB loader (ec8eda0e...) will reject it."
        )
    check_arm_elf(fl4_src, 1, KMOD_MIN_BYTES, KMOD_MAX_BYTES, "FL4.KO")           # ET_REL=1
    check_arm_elf(probe_src, 1, KMOD_MIN_BYTES, KMOD_MAX_BYTES, "LUT_PRB.KO")     # ET_REL=1

    lut_files = collect_lut_files(args.lut)

    out_root = args.out.resolve()
    if args.clean and out_root.exists():
        shutil.rmtree(out_root)

    ext_dir = out_root / "A7R3EXT"
    lut_dir = out_root / "LUT"
    ext_dir.mkdir(parents=True, exist_ok=True)
    lut_dir.mkdir(parents=True, exist_ok=True)

    exported: list[tuple[Path, str]] = []

    plugin_dst = ext_dir / "PLUGIN.SO"
    shutil.copy2(plugin_src, plugin_dst)
    exported.append((plugin_dst, f"<- {plugin_src.relative_to(SDK_DIR)}"))

    fl4_dst = ext_dir / "FL4.KO"
    shutil.copy2(fl4_src, fl4_dst)
    exported.append((fl4_dst, f"<- {fl4_src.relative_to(SDK_DIR)}"))

    probe_dst = ext_dir / "LUT_PRB.KO"
    shutil.copy2(probe_src, probe_dst)
    exported.append((probe_dst, f"<- {probe_src.relative_to(SDK_DIR)}"))

    if not args.no_dual_hud:
        dh_dst = ext_dir / "DUALHUD.BIN"
        if export_dual_hud(dh_dst, args.uxc, fw_lib_dir):
            exported.append((dh_dst, "<- viewStlrec.uxc"))
        dh2_dst = ext_dir / "DUALHUD2.BIN"
        if export_dual_hud_v2(dh2_dst, args.uxc, fw_lib_dir):
            exported.append((dh2_dst, "<- viewStlrec.uxc (v2)"))

    readme_dst = ext_dir / "README.txt"
    write_readme(readme_dst)
    exported.append((readme_dst, "usage guide"))

    for lf in lut_files:
        dst = lut_dir / lf.name
        shutil.copy2(lf, dst)
        try:
            src_note = f"<- {lf.relative_to(SDK_DIR)}"
        except ValueError:
            src_note = f"<- {lf.name}"
        exported.append((dst, src_note))

    print(f"\n[+] Exported SD card files to: {out_root}")
    for dst, note in exported:
        rel = dst.relative_to(out_root).as_posix()
        sz = dst.stat().st_size
        digest = sha256_file(dst)
        print(f"  {rel:<28} {sz:8d} B  sha256={digest[:16]}...  ({note})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
