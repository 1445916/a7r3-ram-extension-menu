#!/usr/bin/env python3
"""A7R3 desktop sidecar.

Protocol: newline-delimited JSON on stdin/stdout.
  request : {"id": 1, "method": "check_env", "params": {}}
  response: {"id": 1, "type": "response", "ok": true, "result": {...}}
  event   : {"type": "event", "event": "log", "data": {"line": "..."}}
            {"type": "event", "event": "step", "data": {"index": 0, "status": "done"}}

stdout is reserved for protocol messages only; all human-readable logging
from child processes is forwarded as "log" events.
"""
import argparse
import hashlib
import importlib.util
import json
import math
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import wave

EXPECTED_SO_SHA256 = "99f161da868d29569943b519b3bf35dea1d2d871ec1d2988647a2cb461d4078f"
# Persistent-entry (Beta) loader pinned by tools/camera_dump/preload_write.py LIB_SHA.
EXPECTED_LOADER_SHA256 = "bdc0cf60c7b85d07c12e551f2ba77e5b4c2486701d29fc65025edeb64f4d99b4"

# Built-in updater: injection payloads + runtime tool scripts synced from GitHub.
UPDATE_REPO = "Kevin2651486613/a7r3-ram-extension-menu"
UPDATE_BRANCH = "main"


def _update_wanted(path: str) -> bool:
    """Files the built-in updater may sync from GitHub: injection payloads
    in prebuilt/ and the runtime Python tools the frozen sidecar executes
    from disk (script dispatch + imports). Everything else is untouched."""
    if path.startswith("prebuilt/"):
        return True
    if path.startswith("tools/") and path.endswith(".py"):
        return True
    if path in ("tools/a7r3_hw_cal.json", "tools/win_driver/wdi-simple.exe"):
        return True
    if "/" not in path and path.endswith(".bat"):
        return True
    return False
DEMO_STEPS = [
    "Request admin rights & install missing Python packages",
    "Verify bundled prebuilt plugin",
    "Temporarily install USB driver",
    "Enter camera Service Mode",
    "Generate dual-HUD runtime payload",
    "Inject plugin into im.elf & verify hooks",
    "Restore native Windows USBSTOR driver",
]

_write_lock = threading.Lock()


def send(obj):
    line = json.dumps(obj, ensure_ascii=False)
    with _write_lock:
        sys.stdout.write(line + "\n")
        sys.stdout.flush()


def emit(event, data):
    send({"type": "event", "event": event, "data": data})


def log(line, step=None):
    emit("log", {"line": line.rstrip(), "step": step})


def step(index, status):
    emit("step", {"index": index, "status": status})


TARGET_IDS = {"std": 0, "slog2": 1, "slog3": 2, "hlg": 3}
SFX_TARGET_RATE = 24000
SFX_CAMERA_MAX_SEC = 1.30  # camera encoder hard cap is ~1.32 s at 24 kHz


def detect_source_from_path(cube_path: pathlib.Path, root_dir: pathlib.Path | None = None) -> str:
    """Mirror tools/cube_to_zplook.py: subfolder name first, then filename."""
    candidates: list[str] = []
    if root_dir is not None:
        try:
            for part in cube_path.relative_to(root_dir).parent.parts:
                low = part.strip().lower()
                if low in TARGET_IDS:
                    return low
                candidates.append(low)
        except ValueError:
            pass
    candidates.append(cube_path.stem.lower())
    for text in candidates:
        if re.search(r"s[-_]?log[-_]?3", text) or re.search(r"(?:^|[^a-z0-9])sl3(?:$|[^a-z0-9])", text) or "sl3sg3" in text:
            return "slog3"
        if re.search(r"s[-_]?log[-_]?2", text) or re.search(r"(?:^|[^a-z0-9])sl2(?:$|[^a-z0-9])", text) or "sl2sg3" in text:
            return "slog2"
        if re.search(r"(?:^|[^a-z0-9])hlg(?:$|[^a-z0-9])", text) or "hlg" in text:
            return "hlg"
    return "std"


def parse_wav_file(path: pathlib.Path):
    """Decode a PCM/float WAV file to (mono float samples, sample_rate, info)."""
    raw = path.read_bytes()
    if len(raw) < 44 or raw[0:4] != b"RIFF" or raw[8:12] != b"WAVE":
        raise ValueError("not a RIFF/WAVE file")
    fmt = None
    data = None
    pos = 12
    while pos + 8 <= len(raw):
        cid = raw[pos:pos + 4]
        csz = struct.unpack_from("<I", raw, pos + 4)[0]
        body = pos + 8
        if body + csz > len(raw):
            csz = len(raw) - body
        if cid == b"fmt " and csz >= 16:
            audio_fmt, channels, rate, _byte_rate, _block, bits = struct.unpack_from("<HHIIHH", raw, body)
            if audio_fmt == 0xFFFE and csz >= 26:
                audio_fmt = struct.unpack_from("<H", raw, body + 24)[0]
            fmt = (audio_fmt, channels, rate, bits)
        elif cid == b"data":
            data = raw[body:body + csz]
            break
        pos = body + csz + (csz & 1)
    if fmt is None or data is None:
        raise ValueError("WAV missing fmt/data chunk")
    audio_fmt, channels, rate, bits = fmt
    if channels < 1:
        raise ValueError("WAV has no channels")
    if audio_fmt == 1:  # PCM int
        if bits == 8:
            vals = [(b - 128) / 128.0 for b in data]
            frame = channels
        elif bits == 16:
            n = len(data) // 2
            vals = [v / 32768.0 for v in struct.unpack(f"<{n}h", data[:n * 2])]
            frame = channels
        elif bits == 24:
            vals = []
            for i in range(0, len(data) - 2, 3):
                v = int.from_bytes(data[i:i + 3], "little", signed=True)
                vals.append(v / 8388608.0)
            frame = channels
        elif bits == 32:
            n = len(data) // 4
            vals = [v / 2147483648.0 for v in struct.unpack(f"<{n}i", data[:n * 4])]
            frame = channels
        else:
            raise ValueError(f"unsupported WAV bit depth: {bits}")
    elif audio_fmt == 3:  # IEEE float
        if bits == 32:
            n = len(data) // 4
            vals = list(struct.unpack(f"<{n}f", data[:n * 4]))
        elif bits == 64:
            n = len(data) // 8
            vals = list(struct.unpack(f"<{n}d", data[:n * 8]))
        else:
            raise ValueError(f"unsupported float WAV bit depth: {bits}")
        frame = channels
    else:
        raise ValueError(f"unsupported WAV format code: {audio_fmt} (compressed WAV is not supported)")
    mono = []
    for i in range(0, len(vals) - frame + 1, frame):
        mono.append(sum(vals[i:i + frame]) / frame)
    info = {"format": "WAV", "audio_fmt": audio_fmt, "channels": channels,
            "sample_rate": rate, "bits": bits, "frames": len(mono),
            "duration_sec": round(len(mono) / rate, 3) if rate else 0}
    return mono, rate, info


def find_ffmpeg():
    exe = None
    env = None
    import os
    env = os.environ.get("A7R3_FFMPEG")
    exe = env or shutil.which("ffmpeg")
    return exe


HOOK_KEYS = [
    "SDK_TAB7_ALIVE", "SDK_TAB7_TEXT_HOOK", "SDK_TAB7_MGR_HOOK",
    "SDK_TAB7_MLT_HOOK", "SDK_TAB7_INSTALLED", "SDK_EV_HOOKS",
    "SDK_DUAL_HOOKS", "SDK_PB_HOOKS", "SDK_SFX_INSTALL_OK",
    "SDK_MTOUCH_HOOKS", "SDK_MASK_INSTALLED", "SDK_LUT_READY",
    "SDK_BULB14_READY", "SDK_ASPECT43_READY", "SDK_WIFI5G_READY",
]


def parse_status_output(text: str) -> dict:
    """Translate console status output into structured fields for the UI."""
    parsed = {"connected": False, "plugin": "unknown", "hooks": {}}
    m = re.search(r"im\.elf\s*PID=(\d+)", text)
    if m:
        parsed["connected"] = True
        parsed["pid"] = int(m.group(1))
    m = re.search(r"(ILCE-7RM3)\s*\(build\s*([0-9A-Za-z_.]+)\)", text)
    if m:
        parsed["model"] = m.group(1)
        parsed["build"] = m.group(2)
    if "addon.log 为空" in text or "addon.log is empty" in text:
        parsed["plugin"] = "not_deployed"
    for key in HOOK_KEYS:
        present = (f"({key})" in text) or re.search(rf"{key}=0x1\b", text) is not None
        parsed["hooks"][key] = bool(present)
    if parsed["hooks"].get("SDK_TAB7_ALIVE"):
        parsed["plugin"] = "running"
    elif parsed["plugin"] == "unknown" and "尚未部署" in text:
        parsed["plugin"] = "not_deployed"
    m = re.search(r"SDK_CFG_LOAD=0x([0-9a-fA-F]+)", text)
    if m:
        parsed["config_applied"] = int(m.group(1), 16)
    return parsed


def _detect_step(output: str) -> int | None:
    """Best-effort one-click phase (0..6) from the last phase marker in output."""
    markers = [
        (0, r"pip install|缺少.*依赖|自动安装.*依赖|keystone"),
        (1, r"demo_native_tab7_ram\.so|预编译|插件产物|ELF32 ARM"),
        (2, r"wdi-simple|绑定临时|安装临时.*驱动|已绑定临时 libusb"),
        (3, r"Service Mode|服务模式|服务终端|握手|认证|切入.*模式"),
        (4, r"dual_hud|双显载荷|viewStlrec"),
        (5, r"dlopen|insmod|部署|钩子|注入"),
        (6, r"还原驱动|卸载临时|restore|USBSTOR"),
    ]
    best_step, best_pos = None, -1
    for step_idx, pattern in markers:
        matches = list(re.finditer(pattern, output, flags=re.IGNORECASE))
        if matches and matches[-1].start() > best_pos:
            best_pos = matches[-1].start()
            best_step = step_idx
    return best_step


# (regex, title, reason, suggestion) — plain-language failure explanations.
# Order matters: more specific patterns first.
FAILURE_PATTERNS = [
    (r"ld\.so\.preload.*非预期|含非预期内容|拒绝自动覆盖|RAM 自检未通过|入口库.*SHA-256 不匹配|SHA-256 不匹",
     "固化写入已中止（未写入闪存）",
     "前置自检未通过，为避免误写闪存程序已自动中止，此次操作未修改相机任何内容。",
     "请按日志提示处理：确认入口库文件完整（重新安装应用）、或人工检查 /etc/ld.so.preload 内容后重试。"),
    (r"urlopen error|HTTP Error|rate limit|WinError 10060|WinError 10054|Name or service not known|Temporary failure in name resolution|Failed to establish a new connection|检查更新失败|更新失败",
     "无法连接 GitHub，更新下载失败",
     "当前计算机无法访问 GitHub 以下载最新注入文件，可能是网络未连接或访问频率受限。",
     "请确认计算机已连接互联网，稍后再次点击「检查更新」；若持续失败，可继续使用当前版本执行注入，已安装功能不受影响。"),
    (r"No module named ['\"]numpy|缺少 numpy",
     "缺少滤镜转换组件（numpy）",
     "滤镜文件转换需要 numpy 组件，当前计算机尚未安装该组件。",
     "请按照运行日志中的提示安装该组件（需联网安装一次），然后重新执行转换。"),
    (r"未检测到已连接的 Sony|No Sony device found|No devices found|未检测到.*相机|USB 总线上未发现 Sony",
     "未检测到相机",
     "程序未在计算机上检测到目标相机。",
     "请确认相机已开机，并通过直连数据线连接（请勿使用扩展坞），且 USB 连接模式设为「大容量存储」，然后重试。"),
    (r"处于 MTP|MTP / PTP 模式|MTP mode|SonyMtpExtCmdDevice|是 MTP|为 MTP",
     "相机 USB 模式不正确",
     "相机仅支持「大容量存储」连接方式，当前使用的其他模式无法进入服务模式。",
     "请在相机上打开 MENU → 设置 → USB连接，将其改为「大容量存储 (Mass Storage)」，然后重试。"),
    (r"No backend available|无法扫描 libusb 设备",
     "暂时无法与相机通信",
     "临时驱动尚未完成绑定，或刚被恢复为原厂驱动，程序无法建立通信通道。",
     "请保持相机开机并勿断开数据线，等待数秒后重试；若刚执行过「恢复驱动」，再次查询时将自动重新绑定。"),
    (r"Access denied|Operation not supported or unimplemented",
     "相机驱动不匹配",
     "当前设备驱动的打开方式不适用于本工具，因此访问被拒绝。",
     "请先点击「恢复驱动」还原驱动，再执行「真机一键注入」重新开始（程序将自动使用正确的临时驱动）。"),
    (r"绑定到 libusb0|安装临时.*驱动失败|wdi-simple.*失败|驱动安装.*失败|libusb0.*(fail|not detected|not bound|未检测)",
     "临时驱动安装失败",
     "注入需要临时为相机加载专用驱动，此步骤失败后无法继续后续流程。",
     "请保持数据线连接，避开相机忙碌时段后重试；若出现权限确认对话框，请点击「允许」。"),
    (r"无法读取机身型号|机型校验未通过|unknown build",
     "无法识别相机型号",
     "本工具仅支持 ILCE-7RM3 的 v3.10 固件。无法读取型号或型号不符时将终止操作，以避免对其他机型造成损害。",
     "请确认相机型号为 ILCE-7RM3 且固件版本为 v3.10；若非该机型，请勿继续操作。"),
    (r"握手失败|authenticate|认证.*失败",
     "与相机身份认证失败",
     "计算机与相机之间的身份认证失败，通常由连接不稳定或相机正处于忙碌状态引起。",
     "请断开数据线，等待数秒后重新连接；避开回放或菜单操作时重试，必要时改用其他直连 USB 接口。"),
    (r"Timed out waiting for Service Mode|等待.*服务模式.*超时",
     "进入服务模式超时",
     "相机未在规定时间内切换到服务模式。",
     "请确认 USB 连接模式为「大容量存储」，保持相机开机且勿操作其开关与菜单，然后重试。"),
    (r"Missing LUT_3D_SIZE|Invalid \.cube|Unsupported 1D|读不懂.*cube",
     "无法解析该 .cube 滤镜文件",
     "该文件可能不是有效的 3D LUT 文件，或内容不完整。",
     "请更换确认完好的 .cube 文件后重试（须为 3D LUT 文件，而非调色预设或其他格式）。"),
    (r"FFmpeg.*not found|FFmpeg decode failed|需要 FFmpeg|未找到 FFmpeg",
     "缺少音频解码组件（FFmpeg）",
     "MP3 文件需要 FFmpeg 解码组件，当前计算机未找到该组件；WAV 文件则无需此组件。",
     "请将音频转换为 WAV 后再导入，或安装 FFmpeg 后重试。"),
    (r"ELF|SHA-256.*不一致|指纹校验失败|MISMATCH|校验.*未通过|insmod.*失败",
     "插件文件校验未通过",
     "随附的插件文件可能已损坏或被替换，出于安全原因程序将拒绝继续使用。",
     "请重新安装本应用（请勿混用来源不明的插件文件），然后重试。"),
    (r"dlopen|无法加载.*插件|部署失败|挂载失败",
     "插件载入失败",
     "插件文件已传输至相机，但在相机内载入失败。",
     "请保持连接并点击重试；若仍失败，请断开数据线，关闭相机并取出电池重启，之后重新执行注入。"),
    (r"PermissionError|拒绝访问|Permission denied|需要管理员|管理员权限",
     "权限不足",
     "此步骤需要管理员权限方可完成，例如更换驱动等操作。",
     "请在权限确认对话框中点击「是」；若未弹出对话框，请右键以管理员身份运行本应用后重试。"),
    (r"USB.*断开|设备已断开|Broken pipe|bulk.*timeout|传输超时|IOError|USBError",
     "与相机连接中断",
     "传输过程中连接中断，通常由数据线松动、使用扩展坞或相机电量不足引起。",
     "请改用直连数据线，确认电量充足，操作过程中勿移动数据线，然后重试。"),
    (r"start offset.*beyond|起始.*超过|音频.*太短|segment is too short",
     "所选音频片段不存在或过短",
     "设置的起始时间已超过音频长度，或剩余片段过短。",
     "请减小「从第几秒开始」的设置后重试。"),
]


def explain_failure(output: str) -> dict:
    text = output or ""
    for pattern, title, reason, suggestion in FAILURE_PATTERNS:
        if re.search(pattern, text, flags=re.IGNORECASE):
            return {"title": title, "reason": reason, "suggestion": suggestion,
                    "step": _detect_step(text)}
    return {"title": "操作未成功",
            "reason": "具体原因见下方运行日志，通常与连接、驱动或相机状态有关。",
            "suggestion": "请保持相机开机并勿断开数据线后重试；仍失败时，请将日志提供给开发者排查。",
            "step": _detect_step(text)}


def parse_lut_output(text: str) -> dict:
    """Translate lut-stat output into structured fields for the UI."""
    parsed = {"fl4_loaded": "a7r3_fl4" in text and "[permanent]" in text, "indicators": {}}
    for key, field in [("SDK_LUT_ABI", "abi"), ("SDK_LUT_PACKS", "packs"),
                       ("SDK_LUT_SEL", "selected"), ("SDK_TOAST_SHOWN", "_toast")]:
        m = re.search(rf"{key}=0x([0-9a-fA-F]+)", text)
        if m and field != "_toast":
            parsed[field] = int(m.group(1), 16)
    parsed["ready"] = "SDK_LUT_READY" in text
    snap_lines = [ln for ln in text.splitlines() if "abi=" in ln and "bulb14=" in ln]
    if snap_lines:
        for k, v in re.findall(r"(\w+)=(-?\d+)", snap_lines[-1]):
            try:
                parsed["indicators"][k] = int(v)
            except ValueError:
                pass
    return parsed


class Sidecar:
    def __init__(self, root: pathlib.Path):
        self.root = root.resolve()
        self._update_cache = None  # (monotonic_ts, result_dict) for update_check

    # ---------- helpers ----------
    def run_streaming_collect(self, argv, timeout=1800):
        """Run a child, forwarding each output line as a log event and
        also returning the collected lines for failure explanation."""
        log("$ " + " ".join(str(a) for a in argv))
        proc = subprocess.Popen(
            argv,
            cwd=str(self.root),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        collected = []
        assert proc.stdout is not None
        for line in proc.stdout:
            log(line)
            collected.append(line.rstrip())
        try:
            code = proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            proc.kill()
            code = proc.wait()
            log(f"Timed out after {timeout}s and was terminated.")
            collected.append(f"Timed out after {timeout}s")
        return code, collected

    def run_streaming(self, argv, timeout=1800):
        code, _lines = self.run_streaming_collect(argv, timeout=timeout)
        return code

    def run_capture(self, argv, timeout=60):
        log("$ " + " ".join(str(a) for a in argv))
        done = subprocess.run(
            argv,
            cwd=str(self.root),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
        )
        output = (done.stdout or "") + (done.stderr or "")
        for line in output.splitlines():
            log(line)
        return done.returncode, output

    # ---------- methods ----------
    def m_ping(self, params):
        return {"pong": True, "version": "0.1.0", "root": str(self.root)}

    def m_check_env(self, params):
        items = []

        def add(name, ok, detail=""):
            items.append({"name": name, "ok": bool(ok), "detail": detail})

        prebuilt = self.root / "prebuilt"
        so = prebuilt / "demo_native_tab7_ram.so"
        if so.exists():
            digest = hashlib.sha256(so.read_bytes()).hexdigest()
            if digest == EXPECTED_SO_SHA256:
                add("Prebuilt plugin .so", True,
                    f"{so.stat().st_size:,} bytes, sha256 {digest[:12]}…")
            elif (self._load_update_state().get("files") or {}).get(
                    "prebuilt/demo_native_tab7_ram.so") == digest:
                add("Prebuilt plugin .so", True,
                    f"已通过内置更新到最新版，{so.stat().st_size:,} bytes, sha256 {digest[:12]}…")
            else:
                add("Prebuilt plugin .so", False,
                    f"{so.stat().st_size:,} bytes, sha256 {digest[:12]}…（与随包版本不一致）")
        else:
            add("Prebuilt plugin .so", False, "missing: prebuilt/demo_native_tab7_ram.so")
        loader = prebuilt / "a7r3_loader_preload.so"
        if loader.exists():
            ldigest = hashlib.sha256(loader.read_bytes()).hexdigest()
            add("Persistent entry loader", ldigest == EXPECTED_LOADER_SHA256,
                f"{loader.stat().st_size:,} bytes, sha256 {ldigest[:12]}…"
                if ldigest == EXPECTED_LOADER_SHA256 else "与固化安装器钉死版本不一致")
        else:
            add("Persistent entry loader", False, "missing: prebuilt/a7r3_loader_preload.so")
        for rel, label in [
            ("prebuilt/a7r3_fl4.ko", "LUT kernel module a7r3_fl4.ko"),
            ("prebuilt/a7r3_lut_probe.ko", "Read-only probe a7r3_lut_probe.ko"),
            ("prebuilt/default-18.bin", "Default 18-look pack"),
            ("prebuilt/a7r3-log-rec709.zplook", "Log/HLG Rec.709 pack"),
            ("tools/win_driver/wdi-simple.exe", "Windows driver helper"),
            ("tools/a7r3_addon_console.py", "Console tool"),
            ("一键注入拓展菜单.bat", "One-click script"),
        ]:
            p = self.root / rel
            add(label, p.exists(), rel if p.exists() else f"missing: {rel}")
        for mod, label, pip in [
            ("keystone", "keystone-engine", "keystone-engine"),
            ("usb", "pyusb", "pyusb"),
            ("Cryptodome", "pycryptodomex", "pycryptodomex"),
        ]:
            found = importlib.util.find_spec(mod) is not None
            add(f"Python package: {label}", found,
                "importable" if found else f"pip install {pip}")
        return {"items": items, "python": sys.version.split()[0],
                "executable": sys.executable}

    # ---------- built-in updater (GitHub) ----------
    def _update_state_path(self):
        return self.root / "update-state.json"

    def _load_update_state(self):
        try:
            return json.loads(self._update_state_path().read_text(encoding="utf-8"))
        except Exception:
            return {}

    @staticmethod
    def _git_blob_sha(data: bytes, rel: str = "") -> str:
        # Git stores text files with LF; Windows checkouts may use CRLF, so
        # normalize line endings for text files before hashing.
        if rel.lower().endswith((".py", ".bat", ".txt", ".md", ".json", ".c", ".h")):
            data = data.replace(b"\r\n", b"\n")
        return hashlib.sha1(f"blob {len(data)}\0".encode() + data).hexdigest()

    @staticmethod
    def _gh_json(url: str, etag=None):
        """GET a GitHub API JSON URL. Returns (data, etag); data is None on
        HTTP 304 (not modified — does not consume rate-limit quota)."""
        headers = {
            "User-Agent": "a7r3-desktop-updater",
            "Accept": "application/vnd.github+json",
            "X-GitHub-Api-Version": "2022-11-28",
        }
        if etag:
            headers["If-None-Match"] = etag
        req = urllib.request.Request(url, headers=headers)
        try:
            with urllib.request.urlopen(req, timeout=30) as resp:
                return json.loads(resp.read().decode("utf-8")), resp.headers.get("ETag")
        except urllib.error.HTTPError as exc:
            if exc.code == 304:
                return None, etag
            raise

    def _plan_from_entries(self, sha, date, message, entries):
        changed = []
        for rel in sorted(p for p in entries if _update_wanted(p)):
            entry = entries[rel]
            target = self.root / rel
            local_sha = self._git_blob_sha(target.read_bytes(), rel) if target.is_file() else None
            if local_sha != entry.get("sha"):
                changed.append({"path": rel, "size": entry.get("size", 0),
                                "blob_sha": entry.get("sha")})
        return {"sha": sha, "short": sha[:7], "date": date,
                "message": message, "changed": changed}

    def _update_plan(self, force=False):
        # GitHub's unauthenticated API allows 60 requests/hour/IP, so cache
        # the upstream tree for an hour (on disk, across launches) and use
        # ETag conditional requests afterwards (304s are quota-free).
        api = "https://api.github.com"
        state = self._load_update_state()
        cache = state.get("check_cache") or {}
        now = time.time()
        cached_entries = None
        if cache.get("entries") and cache.get("sha"):
            cached_entries = {p: {"sha": v[0], "size": v[1]}
                              for p, v in cache["entries"].items()}
            if not force and now - cache.get("checked_at_ts", 0) < 3600:
                return self._plan_from_entries(
                    cache["sha"], cache.get("date", ""), cache.get("message", ""),
                    cached_entries)
        commit, commits_etag = self._gh_json(
            f"{api}/repos/{UPDATE_REPO}/commits/{UPDATE_BRANCH}",
            cache.get("commits_etag"))
        if commit is None:  # 304: upstream head unchanged
            sha = cache["sha"]
            date = cache.get("date", "")
            message = cache.get("message", "")
        else:
            sha = commit.get("sha") or ""
            cinfo = commit.get("commit") or {}
            date = (cinfo.get("committer") or {}).get("date") or ""
            message = ((cinfo.get("message") or "").splitlines() or [""])[0]
        tree, tree_etag = self._gh_json(
            f"{api}/repos/{UPDATE_REPO}/git/trees/{sha}?recursive=1",
            cache.get("tree_etag") if sha == cache.get("sha") else None)
        if tree is None:  # 304: tree unchanged
            entries = cached_entries or {}
        else:
            entries = {e.get("path"): {"sha": e.get("sha"), "size": e.get("size", 0)}
                       for e in tree.get("tree", []) if e.get("type") == "blob"}
        try:
            state["check_cache"] = {
                "checked_at_ts": now,
                "commits_etag": commits_etag or cache.get("commits_etag"),
                "tree_etag": tree_etag or cache.get("tree_etag"),
                "sha": sha, "date": date, "message": message,
                "entries": {p: [v["sha"], v["size"]] for p, v in entries.items()
                            if _update_wanted(p)},
            }
            self._update_state_path().write_text(
                json.dumps(state, ensure_ascii=False), encoding="utf-8")
        except Exception:
            pass
        return self._plan_from_entries(sha, date, message, entries)

    @staticmethod
    def _update_error_text(prefix: str, exc: Exception) -> str:
        headers = getattr(exc, "headers", None) or getattr(exc, "hdrs", None)
        if headers is not None:
            try:
                reset_ts = int(headers.get("X-RateLimit-Reset") or 0)
                if reset_ts:
                    mins = max(1, int((reset_ts - time.time()) / 60) + 1)
                    return (f"{prefix}：GitHub 接口访问频率受限，"
                            f"请于约 {mins} 分钟后重试（期间仍可使用当前版本注入）。")
            except Exception:
                pass
        return f"{prefix}：{exc}"

    def m_update_check(self, params):
        # GitHub unauthenticated API allows 60 requests/hour/IP; cache 5 min.
        if not params.get("force") and self._update_cache is not None:
            ts, cached = self._update_cache
            if time.monotonic() - ts < 300:
                return cached
        try:
            plan = self._update_plan(force=bool(params.get("force")))
        except Exception as exc:
            text = self._update_error_text("检查更新失败", exc)
            log(text)
            return {"exit_code": 1, "output_tail": text, "failure": explain_failure(text)}
        if plan["changed"]:
            log(f"[更新] GitHub 最新提交 {plan['short']}，有 {len(plan['changed'])} 个注入文件可以更新")
        else:
            log(f"[更新] 注入文件已经是最新版（GitHub 提交 {plan['short']}）")
        result = {"exit_code": 0, "up_to_date": not plan["changed"],
                  "latest_sha": plan["short"], "latest_date": plan["date"],
                  "latest_message": plan["message"],
                  "changed": [{"path": c["path"], "size": c["size"]} for c in plan["changed"]],
                  "total_size": sum(c["size"] for c in plan["changed"])}
        self._update_cache = (time.monotonic(), result)
        return result

    def m_update_apply(self, params):
        if os.environ.get("A7R3_DISABLE_UPDATE"):
            text = "更新失败：开发环境已禁用内置更新（A7R3_DISABLE_UPDATE）"
            log(text)
            return {"exit_code": 1, "output_tail": text, "failure": explain_failure(text)}
        try:
            # Prefer the cached plan: if it says everything is current, no
            # network request is needed at all (avoids burning quota).
            plan = self._update_plan(force=False)
            if plan["changed"]:
                try:
                    plan = self._update_plan(force=True)
                except Exception:
                    pass  # keep the cached plan; its pinned sha/blob shas stay valid
        except Exception as exc:
            text = self._update_error_text("下载更新失败", exc)
            log(text)
            return {"exit_code": 1, "output_tail": text, "failure": explain_failure(text)}
        if not plan["changed"]:
            return {"exit_code": 0, "up_to_date": True, "updated": [],
                    "latest_sha": plan["short"], "latest_date": plan["date"]}
        import datetime as _dt
        stamp = _dt.datetime.now().strftime("%Y%m%d%H%M%S")
        staging_root = self.root / ".update-staging" / stamp
        backup_root = self.root / ".update-backup" / stamp
        # Phase 1: download and verify everything before touching live files,
        # so a network failure leaves the installed version untouched.
        staged = []
        try:
            for item in plan["changed"]:
                rel = item["path"]
                url = ("https://raw.githubusercontent.com/" + UPDATE_REPO + "/" +
                       plan["sha"] + "/" + urllib.parse.quote(rel))
                log(f"[更新] 下载 {rel} …")
                req = urllib.request.Request(
                    url, headers={"User-Agent": "a7r3-desktop-updater"})
                with urllib.request.urlopen(req, timeout=60) as resp:
                    data = resp.read()
                if self._git_blob_sha(data, rel) != item["blob_sha"]:
                    raise RuntimeError(f"下载文件校验不通过：{rel}")
                stage_path = staging_root / rel
                stage_path.parent.mkdir(parents=True, exist_ok=True)
                stage_path.write_bytes(data)
                staged.append((rel, hashlib.sha256(data).hexdigest()))
                log(f"[更新] 已下载并校验 {rel}（{len(data):,} 字节）")
        except Exception as exc:
            text = f"更新失败（尚未替换任何文件，原版本保持不变）：{exc}"
            log(text)
            return {"exit_code": 1, "output_tail": text,
                    "failure": explain_failure(text), "updated": []}
        # Phase 2: backup live files, then replace; roll back on any failure.
        applied = []
        try:
            for rel, _digest in staged:
                target = self.root / rel
                target.parent.mkdir(parents=True, exist_ok=True)
                if target.is_file():
                    bak = backup_root / rel
                    bak.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(target, bak)
                os.replace(staging_root / rel, target)
                applied.append(rel)
                log(f"[更新] 已替换 {rel}")
        except Exception as exc:
            log(f"[更新] 替换中断，正在恢复旧文件：{exc}")
            for rel in applied:
                bak = backup_root / rel
                if bak.is_file():
                    try:
                        shutil.copy2(bak, self.root / rel)
                        log(f"[更新] 已恢复 {rel}")
                    except Exception as rb_exc:
                        log(f"[更新] 恢复 {rel} 失败：{rb_exc}")
            text = f"更新失败：{exc}"
            return {"exit_code": 1, "output_tail": text,
                    "failure": explain_failure(text), "updated": applied}
        digests = {rel: digest for rel, digest in staged}
        prev_files = dict(self._load_update_state().get("files") or {})
        prev_files.update(digests)
        state = {"upstream_sha": plan["sha"], "upstream_date": plan["date"],
                 "updated_at": _dt.datetime.now().isoformat(timespec="seconds"),
                 "files": prev_files}
        try:
            self._update_state_path().write_text(
                json.dumps(state, ensure_ascii=False, indent=1), encoding="utf-8")
        except Exception as exc:
            log(f"[更新] 记录更新状态失败：{exc}")
        self._update_cache = None
        log(f"[更新] 全部完成，共更新 {len(applied)} 个文件（GitHub 提交 {plan['short']}）")
        return {"exit_code": 0, "up_to_date": False, "updated": applied,
                "latest_sha": plan["short"], "latest_date": plan["date"]}

    def m_demo(self, params):
        """Simulated one-click flow: exercises the progress/event channel
        end-to-end without touching a camera. Clearly labelled as a demo."""
        log("[DEMO] Simulated run only — no camera/USB/driver access.")
        for i, name in enumerate(DEMO_STEPS):
            step(i, "active")
            log(f"[{i + 1}/{len(DEMO_STEPS)}] {name}")
            time.sleep(0.45)
            step(i, "done")
        log("[DEMO] Done. The real flow uses the same steps via method 'one_click'.")
        return {"demo": True, "exit_code": 0}

    # ---------- LUT conversion ----------
    def m_lut_scan(self, params):
        scan_dir = pathlib.Path(params.get("dir") or (self.root / "lut_cubes"))
        if not scan_dir.is_absolute():
            scan_dir = self.root / scan_dir
        cubes = []
        if scan_dir.is_dir():
            found = [p for p in scan_dir.rglob("*") if p.is_file()
                     and p.suffix.lower() == ".cube" and not p.name.startswith(".")]
            found.sort(key=lambda p: p.relative_to(scan_dir).as_posix().lower())
            for p in found:
                cubes.append({
                    "path": str(p),
                    "relative": p.relative_to(scan_dir).as_posix(),
                    "name": p.name,
                    "source": detect_source_from_path(p, scan_dir),
                    "size": p.stat().st_size,
                })
        return {"dir": str(scan_dir), "exists": scan_dir.is_dir(), "cubes": cubes,
                "count": len(cubes),
                "numpy_available": importlib.util.find_spec("numpy") is not None}

    def m_lut_convert(self, params):
        mode = params.get("mode") or "batch"
        tool = str(self.root / "tools" / "cube_to_zplook.py")
        argv = [sys.executable, tool]
        out_path = None
        if mode == "batch":
            if params.get("out_path"):
                out_path = pathlib.Path(params["out_path"])
                argv += ["-o", str(out_path)]
            else:
                out_path = self.root / "build" / "custom-cubes.zplook"
        elif mode == "single":
            cube = params.get("cube_path") or ""
            if not cube or not pathlib.Path(cube).is_file():
                raise ValueError(f".cube file not found: {cube}")
            argv += ["--cube", str(cube)]
            source = params.get("source") or "auto"
            if source != "auto":
                argv += ["--source", str(source)]
            if params.get("name"):
                argv += ["--name", str(params["name"])[:63]]
            out_path = pathlib.Path(params["out_path"]) if params.get("out_path") else (
                self.root / "build" / (pathlib.Path(cube).stem + ".zplook"))
            argv += ["-o", str(out_path)]
        elif mode == "dir":
            directory = params.get("dir") or ""
            if not directory or not pathlib.Path(directory).is_dir():
                raise ValueError(f"folder not found: {directory}")
            argv += ["--dir", str(directory)]
            out_path = pathlib.Path(params["out_path"]) if params.get("out_path") else (
                self.root / "build" / "custom-cubes.zplook")
            argv += ["-o", str(out_path)]
        elif mode == "builtin":
            out_path = pathlib.Path(params["out_path"]) if params.get("out_path") else (
                self.root / "build" / "a7r3-log-rec709.zplook")
            argv += ["--builtin-log-pack", "-o", str(out_path)]
        else:
            raise ValueError(f"unknown lut_convert mode: {mode}")
        code, lines = self.run_streaming_collect(argv, timeout=3600)
        result = {"exit_code": code, "mode": mode,
                  "output_path": str(out_path) if out_path else None,
                  "output_size": out_path.stat().st_size if out_path and out_path.exists() else None}
        if code != 0:
            result["failure"] = explain_failure("\n".join(lines))
        return result

    # ---------- shutter-sound workbench ----------
    def _decode_audio(self, path: pathlib.Path):
        if path.suffix.lower() == ".wav":
            samples, rate, info = parse_wav_file(path)
            return samples, rate, info
        ffmpeg = find_ffmpeg()
        if not ffmpeg:
            raise ValueError(
                "MP3/other audio needs FFmpeg to decode (not found on PATH). "
                "Install FFmpeg or set A7R3_FFMPEG to ffmpeg.exe, or convert it to WAV first.")
        log(f"Decoding {path.name} with FFmpeg…")
        with tempfile.TemporaryDirectory(prefix="a7r3-sfx-") as td:
            tmp = pathlib.Path(td) / "decoded.wav"
            done = subprocess.run(
                [ffmpeg, "-v", "error", "-i", str(path), "-y", str(tmp)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")
            if done.returncode != 0 or not tmp.exists():
                raise ValueError(f"FFmpeg decode failed: {(done.stderr or '').strip()[:300]}")
            samples, rate, info = parse_wav_file(tmp)
            info["decoded_with"] = "ffmpeg"
            return samples, rate, info

    def m_sfx_probe(self, params):
        path = pathlib.Path(params.get("path") or "")
        if not path.is_file():
            raise ValueError(f"audio file not found: {path}")
        if path.suffix.lower() == ".wav":
            _samples, _rate, info = parse_wav_file(path)
        else:
            ffmpeg = find_ffmpeg()
            info = {"format": path.suffix.lower().lstrip(".").upper() or "audio",
                    "ffmpeg_available": bool(ffmpeg)}
            if ffmpeg:
                done = subprocess.run([ffmpeg, "-hide_banner", "-i", str(path)],
                                      capture_output=True, text=True,
                                      encoding="utf-8", errors="replace")
                text = (done.stderr or "") + (done.stdout or "")
                m = re.search(r"Duration:\s*(\d+):(\d+):([\d.]+)", text)
                if m:
                    info["duration_sec"] = round(int(m.group(1)) * 3600 + int(m.group(2)) * 60 + float(m.group(3)), 3)
                m = re.search(r"Audio:.*?(\d+)\s*Hz", text)
                if m:
                    info["sample_rate"] = int(m.group(1))
        info["path"] = str(path)
        info["size"] = path.stat().st_size
        info["name"] = path.name
        return info

    def m_sfx_convert(self, params):
        src = pathlib.Path(params.get("input_path") or "")
        if not src.is_file():
            raise ValueError(f"audio file not found: {src}")
        start_sec = max(0.0, float(params.get("start_sec") or 0.0))
        duration_sec = float(params.get("duration_sec") or 0.65)
        if duration_sec <= 0:
            duration_sec = 0.65
        duration_sec = min(duration_sec, SFX_CAMERA_MAX_SEC)
        gain_db = float(params.get("gain_db") or 0.0)
        normalize = bool(params.get("normalize", True))

        samples, rate, info = self._decode_audio(src)
        log(f"Input: {src.name} — {info.get('format')}, {rate} Hz, "
            f"{info.get('channels')} ch, {info.get('duration_sec')} s")
        start_frame = int(start_sec * rate)
        segment = samples[start_frame:]
        if not segment:
            raise ValueError(f"start offset {start_sec}s is beyond the end of the audio")
        # Resample (linear interpolation) to 24 kHz mono, trimmed to duration.
        out_frames = min(int(duration_sec * SFX_TARGET_RATE),
                         int(len(segment) * SFX_TARGET_RATE / rate))
        if out_frames < 1:
            raise ValueError("audio segment is too short after trimming")
        truncated = len(segment) / rate > duration_sec + 0.001
        gain = 10 ** (gain_db / 20.0)
        out = []
        for i in range(out_frames):
            pos = i * rate / SFX_TARGET_RATE
            j = int(pos)
            frac = pos - j
            a = segment[j]
            b = segment[j + 1] if j + 1 < len(segment) else a
            out.append((a + (b - a) * frac) * gain)
        peak_in = max((abs(v) for v in out), default=0.0)
        if normalize and peak_in > 0:
            scale = 0.95 / peak_in
            out = [v * scale for v in out]
        peak_out = max((abs(v) for v in out), default=0.0)
        pcm = b"".join(struct.pack("<h", max(-32768, min(32767, int(round(v * 32767)))))
                        for v in out)

        if params.get("output_path"):
            dest = pathlib.Path(params["output_path"])
        else:
            out_dir = pathlib.Path(params["output_dir"]) if params.get("output_dir") else (
                self.root / "build" / "shutter_sfx")
            stem = re.sub(r"[^A-Za-z0-9_\-]+", "_", src.stem).strip("_") or "shutter"
            dest = out_dir / f"{stem}__24k.wav"
        if dest.suffix.lower() != ".wav":
            dest = dest.with_suffix(".wav")
        dest.parent.mkdir(parents=True, exist_ok=True)
        with wave.open(str(dest), "wb") as wf:
            wf.setnchannels(1)
            wf.setsampwidth(2)
            wf.setframerate(SFX_TARGET_RATE)
            wf.writeframes(pcm)
        log(f"Wrote {dest} ({dest.stat().st_size:,} bytes, "
            f"{out_frames / SFX_TARGET_RATE:.2f} s, peak {peak_in:.2f} -> {peak_out:.2f}"
            f"{', trimmed to the requested duration' if truncated else ''})")
        return {"exit_code": 0, "input": info, "output_path": str(dest),
                "output_size": dest.stat().st_size, "output_frames": out_frames,
                "output_duration_sec": round(out_frames / SFX_TARGET_RATE, 3),
                "sample_rate": SFX_TARGET_RATE, "channels": 1, "bits": 16,
                "peak_in": round(peak_in, 4), "peak_out": round(peak_out, 4),
                "truncated": truncated, "start_sec": start_sec,
                "duration_sec_requested": duration_sec}

    def m_one_click(self, params):
        argv = [sys.executable, str(self.root / "tools" / "a7r3_addon_console.py"), "one-click"]
        # Keep the temp drivers bound after injection by default so that
        # status/LUT queries work immediately afterwards; the UI's
        # "restore drivers" action cleans up when the user is done.
        if params.get("keep_driver") is not False:
            argv.append("--keep-driver")
            log("保持临时驱动连接（查询状态更顺畅；用完点「恢复驱动」还原原厂驱动）")
        code, lines = self.run_streaming_collect(argv, timeout=3600)
        result = {"exit_code": code}
        if code != 0:
            result["failure"] = explain_failure("\n".join(lines))
        return result

    def _guarded_argv(self, action):
        """Route status/lut-stat/quit through SonyDriverGuard (run_guarded.py)
        so they work after one-click has restored the stock drivers."""
        for cand in (self.root / "backend" / "run_guarded.py",
                     self.root / "desktop" / "backend" / "run_guarded.py"):
            if cand.exists():
                return [sys.executable, str(cand), str(self.root), action]
        return [sys.executable, str(self.root / "tools" / "a7r3_addon_console.py"), action]

    def _run_with_driver_fallback(self, console_arg, guarded_action):
        """Try the direct console command first (fast path while the temp
        drivers are kept bound after injection); if it fails — the usual
        case after drivers were restored — retry inside SonyDriverGuard,
        which binds the temp driver, switches MSC->Service if needed, and
        restores everything afterwards."""
        argv = [sys.executable, str(self.root / "tools" / "a7r3_addon_console.py"), console_arg]
        code, output = self.run_capture(argv, timeout=120)
        if code == 0:
            return code, output
        log("直接查询未成功（可能已恢复原厂驱动），改用一次性临时驱动会话重试…")
        code2, output2 = self.run_capture(self._guarded_argv(guarded_action), timeout=600)
        if code2 == 0:
            return code2, output2
        # Both attempts failed: keep both outputs so failure classification
        # can match patterns from either attempt.
        return code2, output + "\n" + output2

    def m_status(self, params):
        code, output = self._run_with_driver_fallback("status", "status")
        tail = "\n".join(output.splitlines()[-40:])
        result = {"exit_code": code, "output_tail": tail, "parsed": parse_status_output(output)}
        if code != 0:
            result["failure"] = explain_failure(output)
        return result

    def m_lut_stat(self, params):
        code, output = self._run_with_driver_fallback("lut-stat", "lut-stat")
        tail = "\n".join(output.splitlines()[-40:])
        result = {"exit_code": code, "output_tail": tail, "parsed": parse_lut_output(output)}
        if code != 0:
            result["failure"] = explain_failure(output)
        return result

    def m_restore_driver(self, params):
        code, lines = self.run_streaming_collect(
            [sys.executable, str(self.root / "tools" / "a7r3_addon_console.py"), "restore-driver"])
        result = {"exit_code": code}
        if code != 0:
            result["failure"] = explain_failure("\n".join(lines))
        return result

    def m_persistent(self, params):
        """Beta: wrap tools/install_persistent_entry.py (persistent entry Flash install).

        The desktop UI collects two authorizations (risk acknowledgement +
        explicit confirmations) and passes --approved-flash; the sidecar
        never grants it on its own. Actions: check (read-only) / install /
        zero-wbi / restore / reboot."""
        action = str(params.get("action") or "check")
        if action not in ("check", "install", "zero-wbi", "restore", "reboot"):
            return {"exit_code": 2, "output_tail": f"未知固化操作：{action}"}
        argv = [sys.executable, str(self.root / "tools" / "install_persistent_entry.py"), action]
        if params.get("skip_backup"):
            argv.append("--skip-backup")
        if params.get("approved_flash"):
            argv.append("--approved-flash")
        if params.get("reboot") and action == "install":
            argv.append("--reboot")
        code, lines = self.run_streaming_collect(argv, timeout=1800)
        result = {"exit_code": code, "action": action,
                  "output_tail": "\n".join(lines[-40:])}
        if code != 0:
            result["failure"] = explain_failure("\n".join(lines))
        return result

    def m_quit_plugin(self, params):
        code, output = self._run_with_driver_fallback("quit", "quit")
        result = {"exit_code": code}
        if code != 0:
            result["failure"] = explain_failure(output)
        return result

    def dispatch(self, method, params):
        table = {
            "ping": self.m_ping,
            "check_env": self.m_check_env,
            "demo": self.m_demo,
            "lut_scan": self.m_lut_scan,
            "lut_convert": self.m_lut_convert,
            "sfx_probe": self.m_sfx_probe,
            "sfx_convert": self.m_sfx_convert,
            "one_click": self.m_one_click,
            "status": self.m_status,
            "lut_stat": self.m_lut_stat,
            "restore_driver": self.m_restore_driver,
            "quit_plugin": self.m_quit_plugin,
            "persistent_entry": self.m_persistent,
            "update_check": self.m_update_check,
            "update_apply": self.m_update_apply,
        }
        fn = table.get(method)
        if fn is None:
            raise ValueError(f"unknown method: {method}")
        return fn(params or {})


def _dispatch_script_mode(argv):
    """Frozen-exe script runner.

    The bundled tools invoke each other as ``[sys.executable, "<script>.py", ...]``.
    In development sys.executable is the system Python and that works directly;
    in the PyInstaller-frozen sidecar sys.executable is this exe, so when the
    first argument is a .py path (or -m <module>) we run it with runpy in this
    embedded interpreter instead. Real script files keep their __file__-based
    TOOLS_DIR/SDK_DIR resolution intact.
    """
    import runpy
    if len(argv) > 1 and argv[1].endswith(".py") and pathlib.Path(argv[1]).is_file():
        script = argv[1]
        sys.argv = [script] + argv[2:]
        try:
            runpy.run_path(script, run_name="__main__")
        except SystemExit as exc:
            return exc.code if isinstance(exc.code, int) else (0 if exc.code is None else 1)
        return 0
    if len(argv) > 2 and argv[1] == "-m":
        sys.argv = [argv[2]] + argv[3:]
        try:
            runpy.run_module(argv[2], run_name="__main__", alter_sys=True)
        except SystemExit as exc:
            return exc.code if isinstance(exc.code, int) else (0 if exc.code is None else 1)
        return 0
    return None


def main():
    # Windows consoles may default to a legacy codepage; the protocol is UTF-8.
    try:
        sys.stdin.reconfigure(encoding="utf-8")
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    # Frozen builds bundle libusb0.dll/libusb-1.0.dll into _internal, but the
    # bootloader only adds _internal/pywin32_system32 to PATH, while PyUSB
    # locates libraries by scanning PATH. Put _internal on PATH (and the DLL
    # search path) so usb.core.find() can load its backends after the temp
    # drivers are bound, regardless of System32 leftovers.
    _meipass = getattr(sys, "_MEIPASS", None)
    if _meipass:
        os.environ["PATH"] = _meipass + os.pathsep + os.environ.get("PATH", "")
        if hasattr(os, "add_dll_directory"):
            try:
                os.add_dll_directory(_meipass)
            except Exception:
                pass
    dispatched = _dispatch_script_mode(sys.argv)
    if dispatched is not None:
        raise SystemExit(dispatched)
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", default=".",
                        help="repository root containing tools/a7r3_addon_console.py")
    args = parser.parse_args()
    sidecar = Sidecar(pathlib.Path(args.root))
    emit("ready", {"methods": ["ping", "check_env", "demo", "lut_scan", "lut_convert",
                                "sfx_probe", "sfx_convert", "one_click",
                                "status", "lut_stat", "restore_driver", "quit_plugin",
                                "persistent_entry",
                                "update_check", "update_apply"]})
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
        except json.JSONDecodeError:
            continue
        rid = req.get("id")
        try:
            result = sidecar.dispatch(req.get("method", ""), req.get("params") or {})
            send({"id": rid, "type": "response", "ok": True, "result": result})
        except Exception as exc:  # keep the sidecar alive after a failed method
            send({"id": rid, "type": "response", "ok": False, "error": str(exc)})
            log(f"ERROR in {req.get('method')}: {exc}")


if __name__ == "__main__":
    main()
