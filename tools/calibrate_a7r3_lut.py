#!/usr/bin/env python3
"""Pure-RAM A7R3 v3.10 Hardware LUT Probe & Calibration Tool.

Capabilities:
  1. --gen-target [out.png] : Generate a 1920x1080 64-patch calibration chart.
  2. --test-push            : Non-destructive live USB test of FD_BANK (0x7E61)
                              using pure-RAM packet push & restore (no shutter).
  3. --probe-auto-wait      : Push 9 probes sequentially over USB while polling
                              FD_STAT gappl[1] to auto-advance on each physical
                              shutter press (no manual Enter needed).
  4. --probe-live           : Step through 9 probes interactively via Enter key.
  5. --fit-jpegs <dir>      : Fit empirical 3x3 R_grid, (limited/full601, uv_swap),
                              and CC1 coef[8] polarity/scale from 9 aligned JPEGs
                              and write tools/a7r3_hw_cal.json.
"""

from __future__ import annotations

import argparse
import json
import re
import struct
import sys
import time
from pathlib import Path

import numpy as np

TOOLS_DIR = Path(__file__).resolve().parent
REPO_DIR = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from cube_to_zplook import (  # noqa: E402
    _BT601_RGB_TO_YCC,
    _BT601_YCC_TO_RGB,
    A7R3_STOCK_GAMMA,
    HW_CAL_PATH,
    pack_grid_1620,
    ycbcr_grid_coords,
)

A7R3_LUT_FD_STAT = 0x7E59
A7R3_LUT_FD_BANK = 0x7E61
FLAG_MATRIX_MUL = 1 << 1
BANK_PACKET_SIZE = 2056  # _Static_assert(sizeof(A7r3BankPacket) == 2056)

IDENTITY_MAT_Q10 = [1024, 0, 0, 0, 1024, 0, 0, 0, 1024]
NEUTRAL_COEF = [0, 0, 0, 0, 128, 128, 128, 128]


def _beep(freq: int, ms: int) -> None:
    try:
        import winsound

        # MessageBeep routes through standard Windows audio output (works with speakers/headphones)
        winsound.MessageBeep(winsound.MB_OK if int(freq) >= 1200 else winsound.MB_ICONASTERISK)
        _ = ms
    except Exception:
        pass


class _StatusBanner:
    """Lightweight top-center tkinter status strip inside the 100px top chart margin."""

    def __init__(self) -> None:
        self._state: tuple[str, str] | None = ("正在连接 A7R3 探针通道...", "#374151")
        self._closed = False
        self._thread = None
        try:
            import threading

            t = threading.Thread(target=self._run, daemon=True)
            t.start()
            self._thread = t
        except Exception:
            pass

    def _run(self) -> None:
        try:
            import tkinter as tk

            root = tk.Tk()
            root.overrideredirect(True)
            root.attributes("-topmost", True)
            w, h = 560, 44
            sw = root.winfo_screenwidth()
            x = max(0, (sw - w) // 2)
            root.geometry(f"{w}x{h}+{x}+4")
            lbl = tk.Label(
                root,
                text="正在连接 A7R3...",
                fg="#ffffff",
                bg="#374151",
                font=("Microsoft YaHei UI", 13, "bold"),
            )
            lbl.pack(fill="both", expand=True)

            def _tick() -> None:
                if self._closed:
                    root.quit()
                    return
                st = self._state
                if st is not None:
                    txt, bg = st
                    lbl.config(text=txt, bg=bg)
                    root.configure(bg=bg)
                root.after(80, _tick)

            root.after(50, _tick)
            root.mainloop()
            root.destroy()
            del lbl, root
        except Exception:
            pass
        except Exception:
            pass

    def set(self, text: str, bg: str) -> None:
        self._state = (text, bg)

    def close(self) -> None:
        self._closed = True
        if self._thread is not None:
            try:
                self._thread.join(timeout=1.0)
            except Exception:
                pass


def build_bank_packet_bytes(
    sel: int = 1,
    mask: int = 0xF,
    flags: int = FLAG_MATRIX_MUL,
    grid_enabled: int = 0,
    matrix_q10: list[int] | None = None,
    coef: list[int] | None = None,
    gamma96: list[int] | None = None,
    grid_q7: np.ndarray | None = None,
) -> bytes:
    """Serialize 2056-byte A7r3BankPacket matching src/kmod/a7r3_fl4_abi.h."""
    mat = IDENTITY_MAT_Q10 if matrix_q10 is None else [int(x) for x in matrix_q10]
    co = NEUTRAL_COEF if coef is None else [int(x) for x in coef]
    gam = A7R3_STOCK_GAMMA.astype(np.int32).tolist() if gamma96 is None else [int(x) for x in gamma96]
    if grid_q7 is not None:
        words = pack_grid_1620(grid_q7)
        grid_en = 1
    else:
        words = [0] * 405
        grid_en = int(bool(grid_enabled))

    assert len(mat) == 9 and len(co) == 8 and len(gam) == 96 and len(words) == 405
    blob = struct.pack(
        "<4I9h8hH96I405I",
        int(sel),
        int(mask) & 0xF,
        int(flags),
        grid_en,
        *mat,
        *co,
        0,
        *gam,
        *words,
    )
    assert len(blob) == BANK_PACKET_SIZE
    return blob


# --------------------------------------------------------------------- Pure-RAM ARM32 Syscall Helpers
def _build_fd_bank_off_elf() -> bytes:
    """Tiny ARM32 ELF calling write(0x7E61, 0, 1) (CMD_OFF)."""
    from ram_loader import wrap_arm_elf

    code = struct.pack(
        "<9I",
        0xE3A00C7E,  # mov r0, #0x7e00
        0xE3800061,  # orr r0, r0, #0x61  (A7R3_LUT_FD_BANK = 0x7E61)
        0xE3A01000,  # mov r1, #0
        0xE3A02001,  # mov r2, #1         (A7R3_LUT_BANK_CMD_OFF)
        0xE3A07004,  # mov r7, #4         (__NR_write)
        0xEF000000,  # svc #0
        0xE3A00000,  # mov r0, #0
        0xE3A07001,  # mov r7, #1         (__NR_exit)
        0xEF000000,  # svc #0
    )
    return wrap_arm_elf(code)


def _build_fd_stat_ping_elf(count: int = 0) -> bytes:
    """Tiny ARM32 ELF calling write(0x7E59, 0, count) to emit kmod telemetry in dmesg."""
    from ram_loader import wrap_arm_elf

    c = int(count) & 0xFF
    code = struct.pack(
        "<9I",
        0xE3A00C7E,      # mov r0, #0x7e00
        0xE3800059,      # orr r0, r0, #0x59  (A7R3_LUT_FD_STAT = 0x7E59)
        0xE3A01000,      # mov r1, #0
        0xE3A02000 | c,  # mov r2, #count
        0xE3A07004,      # mov r7, #4
        0xEF000000,      # svc #0
        0xE3A00000,      # mov r0, #0
        0xE3A07001,      # mov r7, #1
        0xEF000000,      # svc #0
    )
    return wrap_arm_elf(code)


def _build_fd_bank_push_elf(pkt_path: str = "/tmp_bt/probe_pkt.bin") -> bytes:
    """Tiny ARM32 ELF reading BANK_PACKET_SIZE bytes from pkt_path and calling write(0x7E61, buf, 2056)."""
    from ram_loader import wrap_arm_elf

    path_bytes = pkt_path.encode("ascii") + b"\x00"
    while len(path_bytes) % 4 != 0:
        path_bytes += b"\x00"

    insns = [
        0xE24DDC08,  # 00: sub sp, sp, #0x800 (2048, ror(8,24)=0x800)
        0xE24DD010,  # 01: sub sp, sp, #16    (2064 B aligned)
        0xE1A0500D,  # 02: mov r5, sp
        0xE28F0000,  # 03: add r0, pc, #imm   (patched below)
        0xE3A01000,  # 04: mov r1, #0         (O_RDONLY)
        0xE3A02000,  # 05: mov r2, #0
        0xE3A07005,  # 06: mov r7, #5         (__NR_open)
        0xEF000000,  # 07: svc #0
        0xE3500000,  # 08: cmp r0, #0
        0xBA000000,  # 09: blt fail           (patched below)
        0xE1A04000,  # 10: mov r4, r0
        0xE3A06000,  # 11: mov r6, #0
        0xE3A02C08,  # 12: mov r2, #2048
        0xE2822008,  # 13: add r2, r2, #8     (2056)
        0xE0422006,  # 14: sub r2, r2, r6
        0xE3520000,  # 15: cmp r2, #0
        0xDA000000,  # 16: ble read_done      (patched below)
        0xE1A00004,  # 17: mov r0, r4
        0xE0851006,  # 18: add r1, r5, r6
        0xE3A07003,  # 19: mov r7, #3         (__NR_read)
        0xEF000000,  # 20: svc #0
        0xE3500000,  # 21: cmp r0, #0
        0xDA000000,  # 22: ble fail           (patched below)
        0xE0866000,  # 23: add r6, r6, r0
        0xEA000000,  # 24: b loop             (patched below)
        0xE1A00004,  # 25: mov r0, r4
        0xE3A07006,  # 26: mov r7, #6         (__NR_close)
        0xEF000000,  # 27: svc #0
        0xE3A00C7E,  # 28: mov r0, #0x7e00
        0xE3800061,  # 29: orr r0, r0, #0x61  (FD_BANK)
        0xE1A01005,  # 30: mov r1, r5
        0xE3A02C08,  # 31: mov r2, #2048
        0xE2822008,  # 32: add r2, r2, #8     (2056)
        0xE3A07004,  # 33: mov r7, #4         (__NR_write)
        0xEF000000,  # 34: svc #0
        0xE2600000,  # 35: rsb r0, r0, #0
        0xE3A07001,  # 36: mov r7, #1         (__NR_exit)
        0xEF000000,  # 37: svc #0
        0xE3A00002,  # 38: mov r0, #2         (fail)
        0xE3A07001,  # 39: mov r7, #1
        0xEF000000,  # 40: svc #0
    ]
    data_off = len(insns) * 4
    insns[3] = 0xE28F0000 | (data_off - (3 * 4 + 8))
    insns[9] = 0xBA000000 | (38 - 9 - 2)
    insns[16] = 0xDA000000 | (25 - 16 - 2)
    insns[22] = 0xDA000000 | (38 - 22 - 2)
    insns[24] = 0xEA000000 | ((12 - 24 - 2) & 0xFFFFFF)

    raw = struct.pack(f"<{len(insns)}I", *insns) + path_bytes
    return wrap_arm_elf(raw)


# --------------------------------------------------------------------- Chart Generator
def _chart_patches_rgb() -> list[tuple[str, tuple[int, int, int]]]:
    """64 sRGB patches: 24 ColorChecker + 16 gray ramp + 12 skin tones + 12 vivid primaries."""
    cc24 = [
        ("CC01 DarkSkin",     (115, 82, 68)),   ("CC02 LightSkin",    (194, 150, 130)),
        ("CC03 BlueSky",      (98, 122, 157)),  ("CC04 Foliage",      (87, 108, 67)),
        ("CC05 BlueFlower",   (133, 128, 177)), ("CC06 BluishGreen",  (103, 189, 170)),
        ("CC07 Orange",       (214, 126, 44)),  ("CC08 PurplishBlue", (80, 91, 166)),
        ("CC09 ModRed",       (193, 90, 99)),   ("CC10 Purple",       (94, 60, 108)),
        ("CC11 YellowGreen",  (157, 188, 64)),  ("CC12 OrangeYellow", (224, 163, 46)),
        ("CC13 Blue",         (56, 61, 150)),   ("CC14 Green",        (70, 148, 73)),
        ("CC15 Red",          (175, 54, 60)),   ("CC16 Yellow",       (231, 199, 31)),
        ("CC17 Magenta",      (187, 86, 149)),  ("CC18 Cyan",         (8, 133, 161)),
        ("CC19 White",        (243, 243, 242)), ("CC20 Neutral8",     (200, 200, 200)),
        ("CC21 Neutral6.5",   (160, 160, 160)), ("CC22 Neutral5",     (122, 122, 121)),
        ("CC23 Neutral3.5",   (85, 85, 85)),    ("CC24 Black",        (52, 52, 52)),
    ]
    grays = [(f"G{i:02d}", (v, v, v)) for i, v in enumerate(np.linspace(12, 245, 16).astype(int))]
    skins = [
        ("SK01", (236, 198, 174)), ("SK02", (222, 178, 148)), ("SK03", (204, 156, 124)),
        ("SK04", (185, 134, 102)), ("SK05", (162, 112, 82)),  ("SK06", (134, 88, 64)),
        ("SK07", (102, 66, 48)),   ("SK08", (242, 194, 182)), ("SK09", (215, 162, 144)),
        ("SK10", (188, 128, 108)), ("SK11", (228, 186, 142)), ("SK12", (196, 148, 106)),
    ]
    vivids = [
        ("VRd", (140, 25, 25)),  ("VRb", (235, 35, 35)),
        ("VGd", (25, 140, 35)),  ("VGb", (40, 225, 55)),
        ("VBd", (25, 45, 155)),  ("VBb", (40, 75, 240)),
        ("VCd", (20, 135, 145)), ("VCb", (35, 215, 230)),
        ("VMd", (145, 30, 135)), ("VMb", (225, 55, 210)),
        ("VYd", (165, 150, 20)), ("VYb", (245, 225, 35)),
    ]
    return cc24 + grays + skins + vivids


def generate_target_chart(out_path: Path) -> Path:
    from PIL import Image, ImageDraw

    W, H = 1920, 1080
    img = Image.new("RGB", (W, H), (16, 16, 16))
    draw = ImageDraw.Draw(img)

    patches = _chart_patches_rgb()
    cols, rows = 8, 8
    mx, my = 160, 100
    gap = 18
    pw = (W - 2 * mx - (cols - 1) * gap) // cols
    ph = (H - 2 * my - (rows - 1) * gap) // rows

    for idx, (_lbl, rgb) in enumerate(patches):
        r, c = divmod(idx, cols)
        x0 = mx + c * (pw + gap)
        y0 = my + r * (ph + gap)
        draw.rectangle([x0, y0, x0 + pw, y0 + ph], fill=rgb)

    for cx, cy in ((70, 70), (W - 70, 70), (70, H - 70), (W - 70, H - 70)):
        draw.rectangle([cx - 24, cy - 24, cx + 24, cy + 24], fill=(240, 240, 240))
        draw.line([(cx - 18, cy), (cx + 18, cy)], fill=(0, 0, 0), width=4)
        draw.line([(cx, cy - 18), (cx, cy + 18)], fill=(0, 0, 0), width=4)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, "PNG")
    print(f"[+] 生成标定色卡图: {out_path} ({W}x{H}, 64 patches)")
    return out_path


# --------------------------------------------------------------------- 9-Probe Sequence
def _make_spatial_grid() -> np.ndarray:
    spatial = np.zeros((5, 9, 9, 3), dtype=np.int32)
    spatial[:, 5:, :, 0] = 24  # axis u >= 5 -> ch0 = +24
    spatial[:, :, 5:, 1] = 24  # axis v >= 5 -> ch1 = +24
    return spatial


def make_probe_packets() -> list[tuple[str, bytes]]:
    """9-probe calibration sequence for exact BIONZ X response, coordinates & CC1 polarity."""
    def uni_grid(ch: int, val: int) -> np.ndarray:
        g = np.zeros((5, 9, 9, 3), dtype=np.int32)
        g[..., ch] = val
        return g

    spatial = _make_spatial_grid()
    return [
        ("00_baseline",     build_bank_packet_bytes(sel=1, mask=0xF, flags=FLAG_MATRIX_MUL)),
        ("01_grid_ch0_p24", build_bank_packet_bytes(sel=2, mask=0xF, flags=FLAG_MATRIX_MUL, grid_q7=uni_grid(0, 24))),
        ("02_grid_ch1_p24", build_bank_packet_bytes(sel=3, mask=0xF, flags=FLAG_MATRIX_MUL, grid_q7=uni_grid(1, 24))),
        ("03_grid_ch2_p24", build_bank_packet_bytes(sel=4, mask=0xF, flags=FLAG_MATRIX_MUL, grid_q7=uni_grid(2, 24))),
        ("04_grid_spatial", build_bank_packet_bytes(sel=5, mask=0xF, flags=FLAG_MATRIX_MUL, grid_q7=spatial)),
        ("05_coef_g4_192",  build_bank_packet_bytes(sel=6, mask=0xF, flags=FLAG_MATRIX_MUL, coef=[0, 0, 0, 0, 192, 128, 128, 128])),
        ("06_coef_g5_192",  build_bank_packet_bytes(sel=7, mask=0xF, flags=FLAG_MATRIX_MUL, coef=[0, 0, 0, 0, 128, 192, 128, 128])),
        ("07_coef_m0_p80",  build_bank_packet_bytes(sel=8, mask=0xF, flags=FLAG_MATRIX_MUL, coef=[80, 0, 0, 0, 128, 128, 128, 128])),
        ("08_coef_m1_p80",  build_bank_packet_bytes(sel=9, mask=0xF, flags=FLAG_MATRIX_MUL, coef=[0, 80, 0, 0, 128, 128, 128, 128])),
    ]


# --------------------------------------------------------------------- Live USB Operations
def _get_stat(sh, dev=None) -> dict[str, int | str]:
    last_exc: Exception | None = None
    for attempt in range(3):
        try:
            out = sh(
                "/tmp_bt/lut_stat_ping; "
                "/bin/busybox dmesg | /bin/busybox grep 'a7r3_fl4: abi=2' | /bin/busybox tail -n 1",
                timeout=8,
            )
            m_gen = re.search(r"\bgen=(\d+)\s+sel=(\d+)", out)
            m_prof = re.search(r"\bprof=(\d+)", out)
            m_gappl = re.search(r"\bgappl=(\d+),(\d+)", out)
            if m_gen and m_gappl:
                return {
                    "gen": int(m_gen[1]),
                    "sel": int(m_gen[2]),
                    "prof": int(m_prof[1]) if m_prof else -1,
                    "gappl_prev": int(m_gappl[1]),
                    "gappl_cap": int(m_gappl[2]),
                    "line": out.strip(),
                }
        except TimeoutError as exc:
            last_exc = exc
            if dev is not None:
                try:
                    while dev.readTerminal():
                        time.sleep(0.02)
                except Exception:
                    pass
            time.sleep(0.25)
    if last_exc is not None:
        raise last_exc
    return {"gen": -1, "sel": -1, "prof": -1, "gappl_prev": -1, "gappl_cap": -1, "line": ""}


def cmd_test_push() -> int:
    from deploy_ram import ensure_service_terminal, open_usb_drivers, shell_command, upload_tmpbt
    from pmca.platform.backend.senser import SenserPlatformBackend
    from pmca.usb.sony import SonySenserCamera

    pkt_id = build_bank_packet_bytes(sel=1, mask=0xF, flags=FLAG_MATRIX_MUL)
    with open_usb_drivers() as driver:
        dev = ensure_service_terminal(driver)
        backend = SenserPlatformBackend(SonySenserCamera(dev))
        sh = lambda cmd, timeout=15: shell_command(dev, cmd, timeout=timeout)

        mods = sh("/bin/busybox cat /proc/modules 2>/dev/null || true")
        if "a7r3_fl4 " not in mods:
            print("[!] a7r3_fl4.ko 尚未加载。", file=sys.stderr)
            return 1

        upload_tmpbt(backend, sh, "/tmp_bt/lut_stat_ping", _build_fd_stat_ping_elf(0), executable=True)
        upload_tmpbt(backend, sh, "/tmp_bt/lut_bank_push", _build_fd_bank_push_elf(), executable=True)
        upload_tmpbt(backend, sh, "/tmp_bt/lut_bank_off", _build_fd_bank_off_elf(), executable=True)
        upload_tmpbt(backend, sh, "/tmp_bt/probe_pkt.bin", pkt_id)

        st0 = _get_stat(sh)
        print(f"[*] 初始状态: gen={st0['gen']}, sel={st0['sel']}, gappl={st0['gappl_prev']},{st0['gappl_cap']}")

        rc_push = sh("/tmp_bt/lut_bank_push; echo PUSH_RC_$?").strip()
        print(f"[*] push 结果: {rc_push}")
        if "PUSH_RC_0" not in rc_push:
            print("[!] FD_BANK push 失败!", file=sys.stderr)
            return 1

        time.sleep(0.1)
        st1 = _get_stat(sh)
        print(f"[+] 激活后状态: gen={st1['gen']}, sel={st1['sel']}")
        if st1["gen"] <= st0["gen"] or st1["sel"] != 1:
            print(f"[!] 状态异常: {st1['line']}", file=sys.stderr)
            sh("/tmp_bt/lut_bank_off")
            return 1

        rc_off = sh("/tmp_bt/lut_bank_off; echo OFF_RC_$?").strip()
        time.sleep(0.1)
        st2 = _get_stat(sh)
        print(f"[+] 恢复后状态: {rc_off} -> gen={st2['gen']}, sel={st2['sel']}")

        sh("/bin/busybox rm -f /tmp_bt/lut_stat_ping /tmp_bt/lut_bank_push /tmp_bt/lut_bank_off /tmp_bt/probe_pkt.bin")
        if st2["sel"] != 0:
            print("[!] 未能恢复 sel=0!", file=sys.stderr)
            return 1
        print("[+] FD_BANK 2056B 纯 RAM 通道校验通过（未触发快门）。")
        return 0


def cmd_probe_auto_wait(first_timeout: int, shot_timeout: int) -> int:
    from deploy_ram import ensure_service_terminal, open_usb_drivers, shell_command, upload_tmpbt
    from pmca.platform.backend.senser import SenserPlatformBackend
    from pmca.usb.sony import SonySenserCamera

    probes = make_probe_packets()
    with open_usb_drivers() as driver:
        dev = ensure_service_terminal(driver)
        backend = SenserPlatformBackend(SonySenserCamera(dev))
        sh = lambda cmd, timeout=15: shell_command(dev, cmd, timeout=timeout)

        mods = sh("/bin/busybox cat /proc/modules 2>/dev/null || true")
        if "a7r3_fl4 " not in mods:
            print("[!] a7r3_fl4.ko 尚未加载，请先确保拓展模块与 LUT 内核模块已就绪。", file=sys.stderr)
            return 1

        upload_tmpbt(backend, sh, "/tmp_bt/lut_stat_ping", _build_fd_stat_ping_elf(0), executable=True)
        upload_tmpbt(backend, sh, "/tmp_bt/lut_bank_push", _build_fd_bank_push_elf(), executable=True)
        upload_tmpbt(backend, sh, "/tmp_bt/lut_bank_off", _build_fd_bank_off_elf(), executable=True)

        st_init = _get_stat(sh, dev)
        if st_init["prof"] != 0:
            print(
                f"[!] 警告: 检测到当前 Gamma 配置 prof={st_init['prof']} != 0！"
                "请务必将相机切换为「PP 关（关闭照片配置文件）」+ 创意风格「标准 (Std)」，否则拍照 Gamma 钩子会旁路。",
                file=sys.stderr,
                flush=True,
            )
            return 2

        banner = _StatusBanner()
        print("\n=== A7R3 9 组硬件实拍自动步进标定 ===")
        print(f"说明: 初始状态 prof=0 (Std), gappl_cap={st_init['gappl_cap']}。脚本自动检测每次物理快门后切换下一组探针。", flush=True)
        try:
            for idx, (label, pkt) in enumerate(probes):
                banner.set(f"[{idx+1}/{len(probes)}] 正在推送 {label}...", "#b45309")
                upload_tmpbt(backend, sh, "/tmp_bt/probe_pkt.bin", pkt)
                out = sh("/tmp_bt/lut_bank_push; echo PUSH_RC_$?").strip()
                if "PUSH_RC_0" not in out:
                    print(f"[!] 第 {idx+1} 组推送失败: {out}", file=sys.stderr, flush=True)
                    return 1
                time.sleep(0.15)
                st0 = _get_stat(sh, dev)
                cap0 = int(st0["gappl_cap"])
                banner.set(f"[{idx+1}/{len(probes)}] {label} — 请按 1 次快门！", "#15803d")
                _beep(880, 120)
                print(f"[{idx+1}/{len(probes)}] 已推送 {label} (sel={st0['sel']}, gen={st0['gen']}, cap0={cap0})，请按 1 次快门...", flush=True)

                wait_limit = first_timeout if idx == 0 else shot_timeout
                t_start = time.monotonic()
                captured = False
                while time.monotonic() - t_start < wait_limit:
                    time.sleep(0.9)
                    try:
                        st_now = _get_stat(sh, dev)
                    except TimeoutError:
                        continue
                    if int(st_now["gappl_cap"]) > cap0:
                        banner.set(f"[{idx+1}/{len(probes)}] 已拍到！正在推送下一组探针...", "#b45309")
                        time.sleep(1.0)
                        _beep(1320, 100)
                        print(
                            f"[OK] 检测到第 {idx+1} 张快门 ({label}): gappl_cap {cap0} -> {st_now['gappl_cap']}",
                            flush=True,
                        )
                        captured = True
                        break
                if not captured:
                    print(f"[!] 等待第 {idx+1} 张快门超时 ({wait_limit}s)，已自动中止并恢复 LUT OFF。", file=sys.stderr, flush=True)
                    return 1
            banner.set("全部 9/9 拍摄完成！LUT 已恢复关闭", "#1d4ed8")
            _beep(1046, 120)
            time.sleep(0.18)
            _beep(1568, 220)
            print("\n[+] 全部 9 组探针实拍已完成！接下来请把这 9 张 JPG 拷入电脑目录后运行：", flush=True)
            print("    python tools/calibrate_a7r3_lut.py --fit-jpegs <JPG目录>", flush=True)
            time.sleep(3.0)
        finally:
            sh("/tmp_bt/lut_bank_off")
            sh("/bin/busybox rm -f /tmp_bt/lut_stat_ping /tmp_bt/lut_bank_push /tmp_bt/lut_bank_off /tmp_bt/probe_pkt.bin")
            banner.close()
            print("[+] 已恢复 LUT OFF (sel=0)。", flush=True)
    return 0


def cmd_probe_live() -> int:
    from deploy_ram import ensure_service_terminal, open_usb_drivers, shell_command, upload_tmpbt
    from pmca.platform.backend.senser import SenserPlatformBackend
    from pmca.usb.sony import SonySenserCamera

    probes = make_probe_packets()
    with open_usb_drivers() as driver:
        dev = ensure_service_terminal(driver)
        backend = SenserPlatformBackend(SonySenserCamera(dev))
        sh = lambda cmd, timeout=15: shell_command(dev, cmd, timeout=timeout)

        upload_tmpbt(backend, sh, "/tmp_bt/lut_stat_ping", _build_fd_stat_ping_elf(0), executable=True)
        upload_tmpbt(backend, sh, "/tmp_bt/lut_bank_push", _build_fd_bank_push_elf(), executable=True)
        upload_tmpbt(backend, sh, "/tmp_bt/lut_bank_off", _build_fd_bank_off_elf(), executable=True)

        print("\n=== A7R3 9 组硬件实拍标定序列 ===")
        try:
            for idx, (label, pkt) in enumerate(probes):
                upload_tmpbt(backend, sh, "/tmp_bt/probe_pkt.bin", pkt)
                out = sh("/tmp_bt/lut_bank_push; echo PUSH_RC_$?").strip()
                st = _get_stat(sh)
                print(f"[{idx+1}/{len(probes)}] 已推送 {label} (gen={st['gen']}, sel={st['sel']}, {out})")
                input("    -> 请手动按快门拍 1 张，完成后按 Enter 继续下一个...")
        finally:
            sh("/tmp_bt/lut_bank_off")
            sh("/bin/busybox rm -f /tmp_bt/lut_stat_ping /tmp_bt/lut_bank_push /tmp_bt/lut_bank_off /tmp_bt/probe_pkt.bin")
            print("[+] 已恢复 LUT OFF (sel=0)。将 9 张 JPG 放入目录后运行: python tools/calibrate_a7r3_lut.py --fit-jpegs <目录>")
    return 0


# --------------------------------------------------------------------- Framing-Free JPEG Calibration Fitter
def _extract_aligned_blocks(jpegs: list[Path], cols: int = 48, rows: int = 32) -> tuple[np.ndarray, np.ndarray]:
    """Extract (K, N, 3) median-like RGB blocks and valid uniform mask from aligned JPEGs."""
    from PIL import Image

    block_rgbs = []
    base_max_std = None
    ref_size = None

    for i, jp in enumerate(jpegs):
        im = Image.open(jp).convert("RGB")
        if ref_size is None:
            ref_size = im.size
        elif im.size != ref_size:
            raise ValueError(f"图片分辨率不一致: {jp.name} 为 {im.size}, 预期 {ref_size}")

        if im.width > 2000:
            tw = 1920
            th = max(64, int(round(im.height * (tw / im.width))))
            im = im.resize((tw, th), Image.Resampling.BOX)

        arr = np.asarray(im, dtype=np.float64) / 255.0
        h, w, _ = arr.shape
        # Exclude top margin (y < 0.14h) so top-center status banner never enters calibration blocks
        xs = np.linspace(0.08 * w, 0.92 * w, cols + 1).astype(int)
        ys = np.linspace(0.14 * h, 0.92 * h, rows + 1).astype(int)

        blk = np.empty((rows * cols, 3), dtype=np.float64)
        stds = np.empty((rows * cols,), dtype=np.float64) if i == 0 else None
        k = 0
        for r in range(rows):
            y0, y1 = ys[r], ys[r + 1]
            # trim inner 70% of each block to reject edges
            my0 = y0 + max(0, (y1 - y0) // 6)
            my1 = y1 - max(0, (y1 - y0) // 6)
            for c in range(cols):
                x0, x1 = xs[c], xs[c + 1]
                mx0 = x0 + max(0, (x1 - x0) // 6)
                mx1 = x1 - max(0, (x1 - x0) // 6)
                patch = arr[my0:my1, mx0:mx1].reshape(-1, 3)
                blk[k] = np.median(patch, axis=0)
                if stds is not None:
                    stds[k] = float(np.max(np.std(patch, axis=0)))
                k += 1
        block_rgbs.append(blk)
        if stds is not None:
            base_max_std = stds

    stack = np.stack(block_rgbs, axis=0)  # (K, N, 3)
    base = stack[0]
    assert base_max_std is not None
    valid = (
        (np.min(base, axis=-1) > 0.03)
        & (np.max(base, axis=-1) < 0.96)
        & (base_max_std < 0.025)
    )
    return stack[:, valid, :], base_max_std[valid]


def _predict_spatial_grid(rgb: np.ndarray, spatial: np.ndarray, space: str, uv_swap: bool) -> np.ndarray:
    yi, ui, vi = ycbcr_grid_coords(rgb, space=space, uv_swap=uv_swap)
    iy = np.minimum(np.floor(yi).astype(np.int32), 3)
    iu = np.minimum(np.floor(ui).astype(np.int32), 7)
    iv = np.minimum(np.floor(vi).astype(np.int32), 7)
    fy, fu, fv = (yi - iy)[:, None], (ui - iu)[:, None], (vi - iv)[:, None]
    out = np.zeros_like(rgb)
    for dy in (0, 1):
        wy = fy if dy else (1.0 - fy)
        for du in (0, 1):
            wu = fu if du else (1.0 - fu)
            for dv in (0, 1):
                wv = fv if dv else (1.0 - fv)
                out += spatial[iy + dy, iu + du, iv + dv] * (wy * wu * wv)
    return out


def cmd_fit_jpegs(jpeg_dir: Path, start_file: str | None = None) -> int:
    if not jpeg_dir.is_dir():
        print(f"[!] 找不到 JPEG 目录: {jpeg_dir}", file=sys.stderr)
        return 1
    jpegs = sorted([p for p in jpeg_dir.iterdir() if p.suffix.lower() in (".jpg", ".jpeg")])
    if start_file:
        target = start_file.strip().lower()
        jpegs = [p for p in jpegs if p.name.lower() >= target]
    if len(jpegs) < 5:
        print(f"[!] 至少需要 5 张按顺序对应的标定 JPG (建议 9 张)，当前仅有 {len(jpegs)} 张", file=sys.stderr)
        return 1
    if len(jpegs) > 9:
        print(f"[*] 发现 {len(jpegs)} 张 JPG，将按文件名顺序使用前 9 张: {[p.name for p in jpegs[:9]]}")
        jpegs = jpegs[:9]

    print(f"[*] 正在读取并提取 {len(jpegs)} 张标定图的无框线像素对齐均匀块: {[p.name for p in jpegs]}")
    samples, _ = _extract_aligned_blocks(jpegs)
    n_valid = samples.shape[1]
    if n_valid < 20:
        print(f"[!] 有效均匀色块过少 ({n_valid})，请确认照片包含丰富彩色块且未严重过曝/抖动。", file=sys.stderr)
        return 1
    print(f"[+] 筛选出 {n_valid} / 1536 个高均匀度未截断采样块（自动剔除顶部状态条、边缘、过曝与死黑区）")

    base = samples[0]
    scale = 24.0 / 256.0
    # Probes 1..3: uniform +24 on ch0, ch1, ch2 (robust median on per-probe unclipped blocks)
    cols = []
    for k in (1, 2, 3):
        unclip = (samples[k].min(axis=1) > 0.02) & (samples[k].max(axis=1) < 0.97)
        diff = (samples[k][unclip] - base[unclip]) / scale
        col_med = np.median(diff, axis=0)
        col_std = np.std(diff, axis=0)
        print(f"    Probe {k} ({jpegs[k].name}, grid ch{k-1}=+24): med={np.round(col_med, 4).tolist()}, std={np.round(col_std, 4).tolist()}")
        cols.append(col_med)
    R_raw = np.column_stack(cols)
    M_ycc = _BT601_RGB_TO_YCC @ R_raw
    off_diag = M_ycc - np.diag(np.diag(M_ycc))
    if float(np.max(np.abs(off_diag))) < 0.02:
        R_grid = _BT601_YCC_TO_RGB @ np.diag(np.diag(M_ycc))
        print(f"[+] 实测 YCbCr 通道串扰 < 0.02，投影正交对角增益 diag(M_ycc @ R_raw) = {np.round(np.diag(M_ycc), 4).tolist()}")
    else:
        R_grid = R_raw
    print(f"[+] 实测 3D 网格响应矩阵 R_grid:\n{np.round(R_grid, 4)}")

    # Probe 4: spatial grid identification across (limited601, full601) x (uv_swap False/True)
    spatial = _make_spatial_grid().astype(np.float64)
    inv_R_t = np.linalg.inv(R_grid).T
    obs_ycc = (samples[4] - base) @ inv_R_t * 256.0

    cand_scores: list[tuple[float, str, bool]] = []
    print("[*] 空间网格坐标系 4 路检验 (Probe 4):")
    for sp in ("limited601", "full601"):
        for sw in (False, True):
            pred = _predict_spatial_grid(base, spatial, space=sp, uv_swap=sw)
            mse = float(np.mean((obs_ycc - pred) ** 2))
            cand_scores.append((mse, sp, sw))
            print(f"    space={sp:10s} uv_swap={str(sw):5s} -> MSE={mse:.3f}")
    cand_scores.sort(key=lambda x: x[0])
    _, best_space, best_uv_swap = cand_scores[0]
    print(f"[+] 最优网格坐标系: space={best_space}, uv_swap={best_uv_swap}")

    cal: dict = {
        "model": "ILCE-7RM3 v3.10",
        "valid_blocks": int(n_valid),
        "space": best_space,
        "grid_scale": 256.0,
        "uv_swap": bool(best_uv_swap),
        "R_grid": np.round(R_grid, 5).tolist(),
        "ycc_grid_gains": [round(float(v), 5) for v in np.diag(M_ycc)],
        "spatial_mse": {f"{sp}_{'swap' if sw else 'noswap'}": round(mse, 4) for mse, sp, sw in cand_scores},
        "cc1_gain_swap": False,
        "cc1_mix_swap": False,
        "cc1_mix_signs": [1.0, 1.0],
        "cc1_gain_scale": 1.0,
        "cc1_mix_scale": 1.0,
    }

    # Probes 5..8: CC1 coef[8] empirical identification using robust median ratios on cyclic quadrants
    ycc0 = base @ _BT601_RGB_TO_YCC.T
    cb0, cr0 = ycc0[:, 1], ycc0[:, 2]

    def _med_ratio(probe_idx: int, x_in: np.ndarray, d_out: np.ndarray, mask: np.ndarray) -> float:
        # Exclude extreme luminance jump outliers (>0.05 dY) if display shifted slightly
        ycc_p = samples[probe_idx] @ _BT601_RGB_TO_YCC.T
        dy = np.abs(ycc_p[:, 0] - ycc0[:, 0])
        m = mask & (dy < 0.04)
        if np.count_nonzero(m) < 5:
            m = mask
        if np.count_nonzero(m) < 3:
            return 0.0
        return float(np.median(d_out[m] / x_in[m]))

    if len(samples) >= 7:
        ycc5 = samples[5] @ _BT601_RGB_TO_YCC.T
        ycc6 = samples[6] @ _BT601_RGB_TO_YCC.T
        c5 = {
            "+Cr->Cr": _med_ratio(5, cr0, ycc5[:, 2] - cr0, cr0 > 0.05),
            "-Cr->Cr": _med_ratio(5, cr0, ycc5[:, 2] - cr0, cr0 < -0.05),
            "+Cb->Cb": _med_ratio(5, cb0, ycc5[:, 1] - cb0, cb0 > 0.05),
            "-Cb->Cb": _med_ratio(5, cb0, ycc5[:, 1] - cb0, cb0 < -0.05),
        }
        c6 = {
            "+Cr->Cr": _med_ratio(6, cr0, ycc6[:, 2] - cr0, cr0 > 0.05),
            "-Cr->Cr": _med_ratio(6, cr0, ycc6[:, 2] - cr0, cr0 < -0.05),
            "+Cb->Cb": _med_ratio(6, cb0, ycc6[:, 1] - cb0, cb0 > 0.05),
            "-Cb->Cb": _med_ratio(6, cb0, ycc6[:, 1] - cb0, cb0 < -0.05),
        }
        print("[*] CC1 半轴增益实测 (Probe 5: coef[4]=192, Probe 6: coef[5]=192):")
        print("    Probe 5 (+50%):", {k: round(v, 3) for k, v in c5.items()})
        print("    Probe 6 (+50%):", {k: round(v, 3) for k, v in c6.items()})
        g4_key = max(c5, key=lambda k: abs(c5[k]))
        g5_key = max(c6, key=lambda k: abs(c6[k]))
        # Silicon baseline is g4=+Cr->Cr, g5=-Cb->Cb
        cal["cc1_gain_swap"] = not g4_key.startswith("+Cr")
        ratios = [abs(c5[g4_key]) / 0.5, abs(c6[g5_key]) / 0.5]
        cal["cc1_gain_scale"] = round(float(np.clip(np.mean(ratios), 0.5, 2.0)), 4)
        print(f"[+] CC1 增益: gain_swap={cal['cc1_gain_swap']} (coef[4]->{g4_key}, coef[5]->{g5_key}), scale={cal['cc1_gain_scale']:.3f}")

    if len(samples) >= 9:
        ycc7 = samples[7] @ _BT601_RGB_TO_YCC.T
        ycc8 = samples[8] @ _BT601_RGB_TO_YCC.T
        m7 = {
            "+Cr->Cb": _med_ratio(7, cr0, ycc7[:, 1] - cb0, cr0 > 0.05),
            "-Cr->Cb": _med_ratio(7, cr0, ycc7[:, 1] - cb0, cr0 < -0.05),
            "+Cb->Cr": _med_ratio(7, cb0, ycc7[:, 2] - cr0, cb0 > 0.05),
            "-Cb->Cr": _med_ratio(7, cb0, ycc7[:, 2] - cr0, cb0 < -0.05),
        }
        m8 = {
            "+Cr->Cb": _med_ratio(8, cr0, ycc8[:, 1] - cb0, cr0 > 0.05),
            "-Cr->Cb": _med_ratio(8, cr0, ycc8[:, 1] - cb0, cr0 < -0.05),
            "+Cb->Cr": _med_ratio(8, cb0, ycc8[:, 2] - cr0, cb0 > 0.05),
            "-Cb->Cr": _med_ratio(8, cb0, ycc8[:, 2] - cr0, cb0 < -0.05),
        }
        print("[*] CC1 交叉耦合实测 (Probe 7: coef[0]=+80, Probe 8: coef[1]=+80):")
        print("    Probe 7 (80/256=0.3125):", {k: round(v, 3) for k, v in m7.items()})
        print("    Probe 8 (80/256=0.3125):", {k: round(v, 3) for k, v in m8.items()})
        k7 = max(m7, key=lambda k: abs(m7[k]))
        k8 = max(m8, key=lambda k: abs(m8[k]))
        cal["cc1_mix_swap"] = not ("Cr->Cb" in k7)
        s0 = 1.0 if m7[k7] >= 0 else -1.0
        s1 = 1.0 if m8[k8] >= 0 else -1.0
        cal["cc1_mix_signs"] = [s0, s1]
        mratios = [abs(m7[k7]) / (80.0 / 256.0), abs(m8[k8]) / (80.0 / 256.0)]
        cal["cc1_mix_scale"] = round(float(np.clip(np.mean(mratios), 0.25, 4.0)), 4)
        print(f"[+] CC1 交叉项: mix_swap={cal['cc1_mix_swap']} ({k7}, {k8}), signs={[s0, s1]}, scale={cal['cc1_mix_scale']:.3f}")

    HW_CAL_PATH.write_text(json.dumps(cal, indent=2), encoding="utf-8")
    print(f"\n[+] 已保存完整实机标定文件: {HW_CAL_PATH}")
    print("    之后直接运行 python tools/cube_to_zplook.py 或双击 打包自定义LUT.bat 即可自动使用实机硅片参数。")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="A7R3 v3.10 Hardware LUT Probe & Calibration Tool")
    ap.add_argument("--gen-target", nargs="?", const=str(REPO_DIR / "build" / "a7r3_cal_target.png"), default=None,
                    help="Generate 1920x1080 64-patch calibration chart PNG")
    ap.add_argument("--test-push", action="store_true", help="Non-destructive live FD_BANK push/restore test via USB")
    ap.add_argument("--probe-auto-wait", action="store_true", help="Push 9 probes and auto-advance on physical shutter presses")
    ap.add_argument("--first-timeout", type=int, default=300, help="Seconds to wait for 1st shutter press (default: 300)")
    ap.add_argument("--shot-timeout", type=int, default=120, help="Seconds to wait for each subsequent shot (default: 120)")
    ap.add_argument("--probe-live", action="store_true", help="Interactive 9-probe live calibration capture (Enter key)")
    ap.add_argument("--fit-jpegs", type=Path, default=None, help="Directory with 9 calibration JPEGs (00..08)")
    ap.add_argument("--start-file", default=None, help="Optional first JPEG filename inside --fit-jpegs dir (e.g. _DSC9920.JPG)")
    args = ap.parse_args()

    if args.gen_target is not None:
        generate_target_chart(Path(args.gen_target))
        return 0
    if args.test_push:
        return cmd_test_push()
    if args.probe_auto_wait:
        return cmd_probe_auto_wait(args.first_timeout, args.shot_timeout)
    if args.probe_live:
        return cmd_probe_live()
    if args.fit_jpegs is not None:
        return cmd_fit_jpegs(args.fit_jpegs, start_file=args.start_file)

    ap.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
