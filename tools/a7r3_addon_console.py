#!/usr/bin/env python3
"""Sony ILCE-7RM3 (A7R3 v3.10) Pure-RAM Extension Menu Console Tool (Experimental)."""
import argparse
import hashlib
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path
import datetime

TOOLS_DIR = Path(__file__).resolve().parent
SDK_DIR = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from env_config import load_local_env  # noqa: E402

load_local_env(SDK_DIR)

from deploy_ram import (  # noqa: E402
    MAX_SO_BYTES,
    SenserPlatformBackend,
    SonySenserCamera,
    cmd_deploy,
    ensure_service_terminal,
    get_verified_im_pid,
    open_usb_drivers,
    read_camera_file_verified,
    require_usb_runtime,
    shell_command,
    validate_arm32_shared_elf,
)
from build_addon import resolve_fw_lib_dir, resolve_llvm_bin, tool_exe  # noqa: E402
from win_usb_driver import (  # noqa: E402
    SonyDriverGuard,
    WDI_SIMPLE_EXE,
    ensure_service_mode_driver_ready,
    format_status_lines as format_win_driver_status,
    is_windows as is_windows_host,
    restore_all_sony_drivers,
)

DEFAULT_SO = SDK_DIR / "build" / "demo_native_tab7_ram.so"
PREBUILT_SO = SDK_DIR / "prebuilt" / "demo_native_tab7_ram.so"
DEFAULT_SRC = SDK_DIR / "src" / "entries" / "demo_native_tab7.c"
GEN_ASSETS = TOOLS_DIR / "gen_md3_assets.py"
BUILD_SCRIPT = TOOLS_DIR / "build_addon.py"

GITHUB_LATEST_RELEASE_API = (
    "https://api.github.com/repos/Kevin2651486613/a7r3-ram-extension-menu/releases/latest"
)
GITHUB_LATEST_SO_URL = (
    "https://github.com/Kevin2651486613/a7r3-ram-extension-menu/releases/latest/download/demo_native_tab7_ram.so"
)
RELEASE_SO_ASSET_NAME = "demo_native_tab7_ram.so"

HOOK_CHECKS = (
    ("SDK_TAB7_ALIVE", "后台工作线程存活"),
    ("SDK_TAB7_TEXT_HOOK=0x1", "原生 TextSprite UTF-8 渲染钩子"),
    ("SDK_TAB7_MGR_HOOK=0x1", "CmnViewProcessDataMgr 纯内存虚表钩子"),
    ("SDK_TAB7_MLT_HOOK=0x1", "PAS_MenuListTab 第 7 大类排版钩子"),
    ("SDK_TAB7_INSTALLED=0x1", "原生第 7 大类设置树节点挂载"),
    ("SDK_EV_HOOKS=0x1", "曝光补偿波轮屏蔽钩子"),
    ("SDK_DUAL_HOOKS=0x1", "水平仪与直方图同显模块"),
    ("SDK_PB_HOOKS=0x1", "相册显示焦点位置钩子"),
    ("SDK_SFX_INSTALL_OK", "自定义电子快门音效钩子"),
    ("SDK_MTOUCH_HOOKS=0x1", "原生菜单触摸控制钩子"),
    ("SDK_PINCH_HOOKS=0x1", "回放双指缩放钩子"),
)

RESTORE_MARKERS = (
    "SDK_TAB7_RESTORED=",
    "SDK_MTOUCH_RESTORED=",
    "SDK_PINCH_RESTORED=",
    "SDK_CERT_RESTORED=",
    "SDK_SFX_RESTORED=",
    "SDK_PB_RESTORED=",
    "SDK_DUAL_RESTORED=",
    "SDK_OSAL_RESTORED=",
    "SDK_IOCTL_RESTORED=",
)


def configure_utf8_stdio() -> None:
    for stream in (sys.stdout, sys.stderr):
        reconf = getattr(stream, "reconfigure", None)
        if callable(reconf):
            try:
                reconf(encoding="utf-8", errors="replace")
            except Exception:
                pass


def validate_runtime_env() -> None:
    if sys.version_info < (3, 10):
        raise RuntimeError(f"需要 Python 3.10+，当前版本为 {sys.version.split()[0]}")
    for p in (BUILD_SCRIPT, DEFAULT_SRC):
        if not p.is_file():
            raise FileNotFoundError(f"缺少必要工程文件: {p}")


def resolve_effective_so(so_path: Path) -> Path:
    """Prefer explicit/build .so when present; fall back to bundled prebuilt/ when using default target."""
    if so_path.is_file():
        return so_path
    if (so_path == DEFAULT_SO or so_path.name == RELEASE_SO_ASSET_NAME) and PREBUILT_SO.is_file():
        return PREBUILT_SO
    return so_path


def validate_so_path(so_path: Path) -> None:
    validate_arm32_shared_elf(so_path)


def open_service_session(force: bool = False, on_wait_senser=None):
    require_usb_runtime()
    driver_ctx = open_usb_drivers()
    driver = driver_ctx.__enter__()
    try:
        dev = ensure_service_terminal(driver, force=force, on_wait_senser=on_wait_senser)
        backend = SenserPlatformBackend(SonySenserCamera(dev))
        sh = lambda cmd, timeout=15: shell_command(dev, cmd, timeout=timeout)
        return driver_ctx, backend, sh
    except Exception:
        driver_ctx.__exit__(None, None, None)
        raise


def get_im_pid(sh, force: bool = False) -> int:
    last_err: Exception | None = None
    for _ in range(3):
        try:
            return get_verified_im_pid(sh, force=force)
        except Exception as exc:
            last_err = exc
            time.sleep(0.3)
    raise RuntimeError(f"未检测到有效的相机主进程 im.elf ({last_err})")


def read_log(sh, tail_lines: int = 0) -> str:
    if tail_lines > 0:
        cmd = f"/bin/busybox tail -n {tail_lines} /tmp_bt/addon.log 2>/dev/null || true"
    else:
        cmd = "/bin/busybox cat /tmp_bt/addon.log 2>/dev/null || true"
    return sh(cmd)


def is_addon_running(log_text: str) -> bool:
    last_alive = max(log_text.rfind("SDK_TAB7_ALIVE"), log_text.rfind("SDK_CERT_ALIVE"))
    if last_alive < 0:
        return False
    last_quit = max(log_text.rfind("SDK_TAB7_QUIT"), log_text.rfind("SDK_CERT_QUIT"))
    return last_alive > last_quit


def current_boot_segment(log_text: str) -> str:
    idx = max(log_text.rfind("SDK_TAB7_ALIVE"), log_text.rfind("SDK_CERT_ALIVE"))
    return log_text[idx:] if idx >= 0 else log_text


def print_hook_summary(log_text: str) -> None:
    running = is_addon_running(log_text)
    seg = current_boot_segment(log_text)
    print("\n--- 功能状态检查 ---")
    print(f"  运行状态: {'[运行中]' if running else '[已停止 / 未加载]'}")
    for token, desc in HOOK_CHECKS:
        ok = token in seg
        mark = "[OK]" if ok else "[--]"
        print(f"  {mark} {desc} ({token})")
    if "SDK_DUAL_NO_LOCAL_PAYLOAD" in seg:
        print(
            "  [NOTE] 未提供本地 a7r3_dual_hud_payload.local.h，水平仪与直方图同显已置灰禁用（纯透传）。\n"
            "         连接相机后运行 `python tools/a7r3_addon_console.py gen-payload --from-camera`\n"
            "         或指定本地 viewStlrec.uxc 生成后执行 `update` 即可启用。"
        )


def safe_quit(sh, timeout_s: float = 4.0) -> bool:
    log_text = read_log(sh)
    if not is_addon_running(log_text):
        print("[*] 当前没有正在运行的拓展菜单实例，无需卸载。")
        return False

    print("[*] 正在发送安全卸载信号 (/tmp_bt/addon_quit)...")
    sh(": > /tmp_bt/addon_quit")
    deadline = time.time() + timeout_s
    latest_log = log_text
    while time.time() < deadline:
        time.sleep(0.25)
        latest_log = read_log(sh, tail_lines=40)
        if not is_addon_running(latest_log) and (
            "SDK_TAB7_QUIT" in latest_log or "SDK_CERT_QUIT" in latest_log
        ):
            break

    if is_addon_running(latest_log):
        raise RuntimeError(
            f"等待 {timeout_s:.1f}s 后旧实例仍未确认退出 (未检测到退出标记)。"
            "为防止重复挂钩造成相机崩溃，已中止部署；请重启相机后再试。"
        )

    print("[+] 已安全卸载并恢复全部原生钩子:")
    for line in latest_log.splitlines()[-15:]:
        if any(m in line for m in RESTORE_MARKERS) or "SDK_TAB7_QUIT" in line or "SDK_CERT_QUIT" in line:
            print(f"    {line}")
    return True


def format_error(exc: Exception) -> str:
    msg = str(exc)
    low = msg.lower()
    if "dl_rc_25" in low:
        return (
            "[!!] 致命加载错误 (DL_RC_25): dlopen 失败。\n"
            "     禁止在同一开机周期内重试！请先关闭相机电源（或重启相机）后再重新部署。"
        )
    if "usb 诊断:" in low or "usb连接" in low:
        return f"[!] {msg}"
    if "no sony device found" in low:
        return "[!] 未检测到 Sony 相机：请确认相机已开机、USB 线已连接且处于大容量存储 (MSC) 或服务模式。"
    if "timed out waiting for service mode" in low or "timeout" in low or "libusb" in low:
        return f"[!] USB 通信超时或断开，请检查数据线或重新插拔后再试。\n     原始信息: {msg}"
    return f"[!] 操作失败: {msg}"


def action_check(so_path: Path) -> int:
    print("=== 离线环境与边界安全自检 ===")
    ok_all = True

    py_ok = sys.version_info >= (3, 10)
    print(f"  [{'OK' if py_ok else 'FAIL'}] Python 版本: {sys.version.split()[0]} (要求 >= 3.10)")
    ok_all &= py_ok

    env_local = SDK_DIR / ".env.local"
    print(f"  [{'OK' if env_local.is_file() else 'INFO'}] 本地环境配置 .env.local: {'已加载' if env_local.is_file() else '未创建 (将使用系统环境变量 / 自动探测)'}")

    effective_so = resolve_effective_so(so_path)
    so_valid = False
    so_err: Exception | None = None
    if effective_so.exists():
        try:
            validate_so_path(effective_so)
            so_valid = True
        except Exception as exc:
            so_err = exc

    llvm_dir = resolve_llvm_bin(None)
    llvm_ok = bool(
        llvm_dir
        and tool_exe(llvm_dir, "clang").is_file()
        and tool_exe(llvm_dir, "ld.lld").is_file()
        and tool_exe(llvm_dir, "llvm-readelf").is_file()
    )
    if llvm_ok:
        print(f"  [OK] LLVM 工具链 (clang + ld.lld + llvm-readelf): {llvm_dir}")
    elif so_valid:
        print("  [INFO] LLVM 工具链: 未安装 (使用预编译 .so 时无需 LLVM；仅修改 C 源码重新编译时需要)")
    else:
        print("  [WARN] LLVM 工具链 (clang + ld.lld + llvm-readelf): 未找到 (Windows 可运行 `winget install LLVM.LLVM`，或直接使用 Release 预编译 .so)")

    fw_dir = resolve_fw_lib_dir(None)
    fw_ok = bool(
        fw_dir
        and (fw_dir / "libc-2.11.2.so").is_file()
        and (fw_dir / "libdl-2.11.2.so").is_file()
        and (fw_dir / "libpthread-2.11.2.so").is_file()
    )
    if fw_ok:
        print(f"  [OK] A7R3 v3.10 系统库 (/lib): {fw_dir}")
    elif so_valid:
        print("  [INFO] A7R3 v3.10 系统库 (/lib): 未本地缓存 (使用预编译 .so 时无需；仅重新编译时需要)")
    else:
        print("  [WARN] A7R3 v3.10 系统库 (/lib): 未找到，编译时连接相机运行 `init-camera` 或 `one-click` 可自动提取")

    for pkg, desc in (
        ("keystone", "Keystone ARM 汇编"),
        ("usb", "PyUSB / libusb 驱动"),
        ("Cryptodome", "PyCryptodomex 认证加密"),
        ("pmca", "USB Service Mode 通信层"),
    ):
        if pkg == "Cryptodome":
            spec = importlib.util.find_spec("Cryptodome") or importlib.util.find_spec("Crypto")
        else:
            spec = importlib.util.find_spec(pkg)
        found = spec is not None
        extra_note = ""
        if found and pkg == "usb":
            try:
                import usb.backend.libusb0 as l0
                import usb.backend.libusb1 as l1

                has_native = (l1.get_backend() is not None) or (l0.get_backend() is not None)
            except Exception:
                has_native = False
            if not has_native:
                found = False
                if sys.platform == "win32":
                    extra_note = " — 未检测到 libusb 运行时驱动，请使用根目录 `一键注入拓展菜单.bat` 自动装配并在结束后还原"
                elif sys.platform == "darwin":
                    extra_note = " — 未检测到 libusb 原生库，请运行 `brew install libusb`"
                else:
                    extra_note = " — 未检测到 libusb 原生库，请安装 `libusb-1.0-0` 并配置 udev 权限"
        elif not found and pkg in ("keystone", "usb", "Cryptodome"):
            extra_note = " — 请运行 `pip install -r requirements.txt`"
        elif pkg == "pmca":
            from deploy_ram import _USB_IMPORT_ERR

            if not found:
                extra_note = f" — 未找到内置 {TOOLS_DIR / 'vendor' / 'pmca'} (可确认文件完整或在 .env.local 设置 A7R3_PMCA_DIR)"
            elif _USB_IMPORT_ERR is not None:
                found = False
                extra_note = f" — 加载失败 ({_USB_IMPORT_ERR})，请运行 `pip install -r requirements.txt`"
            else:
                origin = Path(spec.origin).resolve() if spec and spec.origin else None
                vendored_dir = (TOOLS_DIR / "vendor" / "pmca").resolve()
                if origin is not None and (origin == vendored_dir or vendored_dir in origin.parents):
                    extra_note = " — 已内置精简版 (MIT, tools/vendor/pmca)"
                elif origin is not None:
                    extra_note = f" — 已就绪 ({origin.parent})"

        if found:
            status_str = extra_note.lstrip(" — ") if extra_note else "已就绪"
        else:
            status_str = extra_note.lstrip(" — ") if extra_note else "未检测到"
        print(f"  [{'OK' if found else 'WARN'}] Python 包 {pkg} ({desc}): {status_str}")

    try:
        from ram_loader.terminal_shell import shell_command as _sc  # noqa: F401
        from ram_loader.build_mem_writer import build_mem_writer_elf as _mw  # noqa: F401
        from ram_loader.build_show_hex import build_show_hex_elf as _sh  # noqa: F401
        helpers_ok = True
        helpers_msg = "已内置 (GPL-3.0)"
    except Exception as exc:
        helpers_ok = False
        helpers_msg = f"加载失败 ({exc})"
    print(f"  [{'OK' if helpers_ok else 'WARN'}] 内置注入助手 (terminal_shell / mem_writer / show_hex): {helpers_msg}")

    if is_windows_host():
        wdi_ok = WDI_SIMPLE_EXE.is_file()
        print(
            f"  [{'OK' if wdi_ok else 'WARN'}] Windows 一键驱动助手 (win_driver/wdi-simple.exe): "
            f"{WDI_SIMPLE_EXE if wdi_ok else '未找到'}"
        )
        try:
            for dline in format_win_driver_status():
                print(f"      - {dline}")
        except Exception:
            pass

    try:
        from gen_dual_hud_payload import DEFAULT_BIN_OUT, find_local_uxc, validate_runtime_bin

        if DEFAULT_BIN_OUT.is_file():
            try:
                validate_runtime_bin(DEFAULT_BIN_OUT)
                payload_msg = f"已就绪 (运行时载荷 build/{DEFAULT_BIN_OUT.name})"
            except Exception as exc:
                payload_msg = f"缓存损坏 ({exc})，下次部署将自动从相机重新提取"
        elif (found_uxc := find_local_uxc(fw_dir)) is not None:
            payload_msg = f"未生成，但已检测到 {found_uxc.name} (部署时将自动生成运行时载荷)"
        else:
            payload_msg = "未缓存 (一键注入/部署时将自动从已连接相机只读提取并上传 /tmp_bt/dual_hud_payload.bin)"
    except Exception:
        payload_msg = "未缓存"
    print(f"  [INFO] 运行时 Dual-HUD 载荷: {payload_msg}")

    if so_valid:
        if effective_so == PREBUILT_SO and not so_path.exists():
            print(f"  [OK] 随库内置预编译插件 ELF32 ARM 校验通过: prebuilt/{effective_so.name} ({effective_so.stat().st_size} bytes)")
        else:
            print(f"  [OK] 插件产物 ELF32 ARM 校验通过: {effective_so.name} ({effective_so.stat().st_size} bytes)")
    elif so_err is not None:
        print(f"  [FAIL] 插件产物校验失败: {so_err}")
        ok_all = False
    else:
        print(f"  [INFO] 插件产物尚未准备: {so_path} (请恢复 prebuilt/ 或运行 build 编译)")

    return 0 if ok_all else 1


def action_deploy(so_path: Path, force: bool = False) -> int:
    validate_runtime_env()
    so_path = resolve_effective_so(so_path)
    validate_so_path(so_path)

    print(f"[*] 准备纯内存部署: {so_path.name} ({so_path.stat().st_size} bytes)")
    print("[*] 安全模式: 仅写入 /tmp_bt (tmpfs) 与 im.elf 内存，零 NAND Flash 写入。")
    driver_ctx, backend, sh = open_service_session(force=force)
    try:
        pid = get_im_pid(sh, force=force)
        print(f"[+] 相机主机进程 im.elf PID={pid}")
        if is_addon_running(read_log(sh)):
            print("[*] 检测到旧版实例正在运行，先执行安全无损卸载...")
            safe_quit(sh)
            time.sleep(0.3)

        rc = cmd_deploy(backend, sh, so_path, open_now=False, force=force)
        time.sleep(0.3)
        log_text = read_log(sh)
        print_hook_summary(log_text)
        print("\n[+] 部署完成! 使用方式: 相机按 MENU -> 顶栏第 7 个大类 (拓展菜单)")
        return rc
    finally:
        driver_ctx.__exit__(None, None, None)


def action_status(force: bool = False) -> int:
    driver_ctx, _, sh = open_service_session(force=force)
    try:
        pid = get_im_pid(sh, force=force)
        print(f"[+] 相机已连接，主进程 im.elf PID={pid}")
        full_log = read_log(sh)
        if not full_log.strip():
            print("[*] 当前 /tmp_bt/addon.log 为空（本轮开机尚未部署过插件）。")
            return 0
        print_hook_summary(full_log)
        tail = "\n".join(full_log.splitlines()[-20:])
        print("\n--- 最近日志 (tail 20) ---")
        print(tail)
        return 0
    finally:
        driver_ctx.__exit__(None, None, None)


def action_log(force: bool = False, tail_lines: int = 200, pattern: str = "") -> int:
    """Print the on-camera addon log, optionally filtered by a substring."""
    driver_ctx, _, sh = open_service_session(force=force)
    try:
        pid = get_im_pid(sh, force=force)
        print(f"[+] 相机已连接，主进程 im.elf PID={pid}")
        text = sh(f"/bin/busybox tail -n {int(tail_lines)} /tmp_bt/addon.log 2>/dev/null || true")
        if not text.strip():
            print("[*] /tmp_bt/addon.log 为空（本轮开机尚未部署插件，或日志已被清空）。")
            return 0
        lines = text.splitlines()
        if pattern:
            lines = [ln for ln in lines if pattern in ln]
        head = f"--- addon.log 末 {tail_lines} 行"
        if pattern:
            head += f" 中匹配 {pattern!r} 的 {len(lines)} 行"
        else:
            head += f"（{len(lines)} 行）"
        print(head + " ---")
        for ln in lines:
            print(ln)
        return 0
    finally:
        driver_ctx.__exit__(None, None, None)


def action_open(force: bool = False) -> int:
    driver_ctx, _, sh = open_service_session(force=force)
    try:
        pid = get_im_pid(sh, force=force)
        log_text = read_log(sh)
        if not is_addon_running(log_text):
            print(f"[!] 相机主进程 PID={pid} 在线，但拓展菜单尚未部署或已卸载，请先部署。")
            return 1
        sh(": > /tmp_bt/addon_open")
        time.sleep(0.3)
        print("[+] 已触发打开相机屏幕上的 MD3 拓展菜单。")
        return 0
    finally:
        driver_ctx.__exit__(None, None, None)


def action_quit(force: bool = False) -> int:
    driver_ctx, _, sh = open_service_session(force=force)
    try:
        pid = get_im_pid(sh, force=force)
        print(f"[+] 相机已连接，主进程 im.elf PID={pid}")
        safe_quit(sh)
        return 0
    finally:
        driver_ctx.__exit__(None, None, None)


def action_build(so_path: Path) -> int:
    validate_runtime_env()
    src_text = DEFAULT_SRC.read_text(encoding="utf-8", errors="replace")
    if "md3_demo_labels.h" in src_text:
        print("[*] 步骤 1/2: 生成 MD3 中文点阵字模...")
        res1 = subprocess.run([sys.executable, str(GEN_ASSETS)], capture_output=False)
        if res1.returncode != 0:
            print(f"[!] 字模生成失败 (exit={res1.returncode})")
            return res1.returncode
        print("[*] 步骤 2/2: 交叉编译 ARMv7 纯内存插件 (.so)...")
    else:
        print("[*] 交叉编译原生第 7 大类 (Route A1) 纯内存插件 (.so)...")

    res2 = subprocess.run(
        [sys.executable, str(BUILD_SCRIPT), "--src", str(DEFAULT_SRC), "--out", str(so_path)],
        capture_output=False,
    )
    if res2.returncode != 0:
        print(f"[!] 编译失败 (exit={res2.returncode})")
        return res2.returncode

    validate_so_path(so_path)
    print(f"[+] 编译成功: {so_path} ({so_path.stat().st_size} bytes)")
    return 0


def action_gen_payload(from_camera: bool = False, force: bool = False) -> int:
    from gen_dual_hud_payload import (
        CAMERA_UXC_PATH,
        DEFAULT_BIN_OUT,
        find_local_uxc,
        generate_runtime_bin,
        pull_uxc_from_camera,
    )

    if not from_camera:
        uxc_path = find_local_uxc()
        if uxc_path is not None:
            out = generate_runtime_bin(uxc_path.read_bytes(), out_path=DEFAULT_BIN_OUT)
            print(f"[+] 已从本地固件文件生成运行时双显载荷: {out} (来源: {uxc_path})")
            return 0
        print("[*] 本地未检测到 viewStlrec.uxc，尝试从已连接相机只读读取...")

    print(f"[*] 正在从相机只读获取 {CAMERA_UXC_PATH} (零闪存写入)...")
    uxc_bytes = pull_uxc_from_camera(force=force)
    out = generate_runtime_bin(uxc_bytes, out_path=DEFAULT_BIN_OUT)
    print(f"[+] 已从相机本机生成运行时双显载荷: {out}")
    print("[*] 部署时将自动上传至相机 /tmp_bt/dual_hud_payload.bin (纯 RAM，无需重新编译 .so)。")
    return 0


def action_init_camera(force: bool = False) -> int:
    """Pull 3 /lib linking libraries + viewStlrec.uxc read-only from connected A7R3."""
    from gen_dual_hud_payload import CAMERA_UXC_PATH, DEFAULT_BIN_OUT, generate_runtime_bin

    out_lib_dir = SDK_DIR / "firmware" / "lib"
    out_lib_dir.mkdir(parents=True, exist_ok=True)
    lib_files = (
        "/lib/libc-2.11.2.so",
        "/lib/libdl-2.11.2.so",
        "/lib/libpthread-2.11.2.so",
    )

    print("[*] 正在连接相机只读初始化本地开发环境（零闪存写入，产出均位于 .gitignore 目录）...")
    # open_service_session() already entered the USB driver context; exit it exactly once here.
    driver_ctx, backend, sh = open_service_session(force=force)
    try:
        for remote_p in lib_files:
            data = read_camera_file_verified(backend, sh, remote_p)
            dst = out_lib_dir / Path(remote_p).name
            dst.write_bytes(data)
            print(f"[+] 已保存 {dst} ({len(data)} bytes)")

        uxc_bytes = read_camera_file_verified(backend, sh, CAMERA_UXC_PATH)
        out_bin = generate_runtime_bin(uxc_bytes, out_path=DEFAULT_BIN_OUT)
        print(f"[+] 已生成运行时双显载荷: {out_bin}")
    finally:
        driver_ctx.__exit__(None, None, None)

    print("[+] 本地开发环境初始化完成！现在可以直接运行 `check` / `build` / `update`。")
    return 0


def action_update(so_path: Path, force: bool = False) -> int:
    rc = action_build(so_path)
    if rc != 0:
        return rc
    print("")
    return action_deploy(so_path, force=force)


def action_restore_driver() -> int:
    if not is_windows_host():
        print("[*] 当前为非 Windows 系统，无需还原 Windows USB 驱动。")
        return 0
    res = restore_all_sony_drivers(verbose=True)
    if res["errors"] or res["remaining"]:
        print("[!] 仍有临时 Sony libusb-win32 驱动残留，请确认未有程序占用设备并以管理员重试。")
        return 1
    return 0


def _sources_newer_than(so_path: Path) -> bool:
    if not so_path.is_file():
        return True
    so_mtime = so_path.stat().st_mtime
    watch_files: list[Path] = [BUILD_SCRIPT]
    for sub in ("core", "modules", "entries"):
        sub_dir = SDK_DIR / "src" / sub
        if sub_dir.is_dir():
            watch_files.extend(sub_dir.glob("*.c"))
            watch_files.extend(sub_dir.glob("*.h"))
    return any(p.is_file() and p.stat().st_mtime > so_mtime for p in watch_files)


def _has_llvm_toolchain() -> bool:
    llvm_dir = resolve_llvm_bin(None)
    return bool(
        llvm_dir
        and tool_exe(llvm_dir, "clang").is_file()
        and tool_exe(llvm_dir, "ld.lld").is_file()
        and tool_exe(llvm_dir, "llvm-readelf").is_file()
    )


def _missing_python_deps() -> list[str]:
    missing: list[str] = []
    if importlib.util.find_spec("keystone") is None:
        missing.append("keystone-engine")
    if importlib.util.find_spec("usb") is None:
        missing.append("pyusb")
    if importlib.util.find_spec("Cryptodome") is None and importlib.util.find_spec("Crypto") is None:
        missing.append("pycryptodomex")
    return missing


def ensure_python_deps() -> int | None:
    """Install requirements.txt if core packages are missing and re-exec so imports reload cleanly."""
    missing = _missing_python_deps()
    if not missing:
        return None
    if os.environ.get("A7R3_PIP_BOOTSTRAPPED") == "1":
        raise RuntimeError(
            f"自动安装 Python 依赖后仍缺少包 {missing}，请手动执行 `pip install -r requirements.txt` 检查安装环境。"
        )
    req_file = SDK_DIR / "requirements.txt"
    print(f"[*] 检测到缺少 Python 依赖 ({', '.join(missing)})，正在自动执行 `pip install -r requirements.txt`...")
    res = subprocess.run([sys.executable, "-m", "pip", "install", "-r", str(req_file)], capture_output=False)
    if res.returncode != 0:
        raise RuntimeError(
            f"自动安装依赖失败 (exit={res.returncode})。请检查网络后手动运行 `pip install -r requirements.txt`。"
        )
    env = dict(os.environ)
    env["A7R3_PIP_BOOTSTRAPPED"] = "1"
    reexec = subprocess.run([sys.executable, *sys.argv], env=env, capture_output=False)
    return reexec.returncode


def _resolve_release_so_target() -> tuple[str, int | None, str | None, str]:
    custom_url = os.environ.get("A7R3_RELEASE_SO_URL", "").strip()
    if custom_url:
        return custom_url, None, None, "custom"

    req = urllib.request.Request(
        GITHUB_LATEST_RELEASE_API,
        headers={
            "Accept": "application/vnd.github+json",
            "User-Agent": "a7r3-ram-extension-menu",
        },
    )
    try:
        with urllib.request.urlopen(req, timeout=15) as resp:
            data = json.loads(resp.read().decode("utf-8", errors="replace"))
        tag_name = str(data.get("tag_name") or "latest")
        for asset in data.get("assets") or ():
            if asset.get("name") == RELEASE_SO_ASSET_NAME and asset.get("browser_download_url"):
                url = str(asset["browser_download_url"])
                raw_size = asset.get("size")
                exp_size = int(raw_size) if isinstance(raw_size, int) and raw_size > 0 else None
                digest = str(asset.get("digest") or "").strip().lower()
                exp_sha = digest[7:] if digest.startswith("sha256:") and len(digest) == 71 else None
                return url, exp_size, exp_sha, tag_name
    except Exception:
        pass
    return GITHUB_LATEST_SO_URL, None, None, "latest"


def download_prebuilt_so(dest_path: Path, timeout_s: float = 25.0) -> Path:
    """Download prebuilt ARM32 ELF .so from GitHub Releases with size/SHA-256/ELF validation."""
    url, exp_size, exp_sha, tag_name = _resolve_release_so_target()
    dest_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = dest_path.with_name(dest_path.name + ".part")
    req = urllib.request.Request(url, headers={"User-Agent": "a7r3-ram-extension-menu"})
    hasher = hashlib.sha256()
    total = 0

    try:
        with urllib.request.urlopen(req, timeout=timeout_s) as resp, tmp_path.open("wb") as out_f:
            while True:
                chunk = resp.read(65536)
                if not chunk:
                    break
                total += len(chunk)
                if total > MAX_SO_BYTES:
                    raise RuntimeError(
                        f"下载的预编译插件超过大小上限 ({total} > {MAX_SO_BYTES} bytes)"
                    )
                hasher.update(chunk)
                out_f.write(chunk)

        if exp_size is not None and total != exp_size:
            raise RuntimeError(f"下载大小校验失败: 期望 {exp_size} bytes，实际 {total} bytes")
        got_sha = hasher.hexdigest()
        if exp_sha is not None and got_sha != exp_sha:
            raise RuntimeError(f"SHA-256 校验失败: 期望 {exp_sha}，实际 {got_sha}")

        validate_so_path(tmp_path)
        tmp_path.replace(dest_path)
        print(f"[+] 已拉取预编译插件 ({tag_name}): {dest_path} ({total} bytes, SHA-256={got_sha[:16]}...)")
        return dest_path
    except Exception:
        try:
            tmp_path.unlink(missing_ok=True)
        except Exception:
            pass
        raise


def action_download_so(so_path: Path) -> int:
    download_prebuilt_so(so_path)
    return 0


def action_one_click(
    so_path: Path,
    force: bool = False,
    rebuild: bool = False,
    keep_driver: bool = False,
) -> int:
    """Full end-to-end flow: auto deps -> auto prebuilt/build -> driver swap -> RAM deploy -> restore drivers."""
    boot_rc = ensure_python_deps()
    if boot_rc is not None:
        return boot_rc

    validate_runtime_env()
    print("=== Sony A7R3 一键纯 RAM 注入全流程 ===")
    if is_windows_host():
        print("[*] 模式: 自动切换临时 libusb-win32 驱动 -> 注入部署 -> 完成后自动全部还原。")

    so_valid = False
    using_prebuilt = False
    if not rebuild:
        if so_path.is_file():
            try:
                validate_so_path(so_path)
                so_valid = True
            except Exception:
                so_valid = False
        elif (so_path == DEFAULT_SO or so_path.name == RELEASE_SO_ASSET_NAME) and PREBUILT_SO.is_file():
            try:
                validate_so_path(PREBUILT_SO)
                so_path = PREBUILT_SO
                so_valid = True
                using_prebuilt = True
            except Exception:
                so_valid = False

    llvm_ready = _has_llvm_toolchain()
    need_build = False

    if so_valid:
        need_build = bool(rebuild or (not using_prebuilt and llvm_ready and _sources_newer_than(so_path)))
    elif not rebuild and (so_path == DEFAULT_SO or so_path.name == RELEASE_SO_ASSET_NAME):
        print(f"[*] 未检测到本地或内置 {so_path.name}，正在从 GitHub Releases 自动拉取最新预编译插件...")
        try:
            download_prebuilt_so(so_path)
            so_valid = True
        except Exception as dl_exc:
            if llvm_ready:
                print(f"[!] 自动拉取预编译插件失败 ({dl_exc})，本机已安装 LLVM，将改为自动从源码编译。")
                need_build = True
            else:
                raise RuntimeError(
                    f"未检测到本地或内置 {so_path.name}，且从 GitHub Releases 自动拉取失败 ({dl_exc})。\n"
                    f"- 请检查网络（或设置镜像环境变量 A7R3_RELEASE_SO_URL），手动下载后放入 {so_path}：\n"
                    f"  {GITHUB_LATEST_SO_URL}\n"
                    "- 或开发者安装 LLVM 后自行编译：Windows 运行 `winget install LLVM.LLVM` 后加 `--rebuild`。"
                ) from dl_exc
    else:
        need_build = True

    if need_build and not llvm_ready:
        raise RuntimeError(
            f"未找到可用插件 {so_path}，且本机未安装 LLVM 工具链。\n"
            f"- 普通用户（无需安装 LLVM）：请从 GitHub Releases 下载预编译 `{RELEASE_SO_ASSET_NAME}` 放入 `build/` 后重试；\n"
            "- 开发者编译源码：Windows 可运行 `winget install LLVM.LLVM` 后重试（会自动探测默认安装路径）。"
        )

    with SonyDriverGuard(auto_restore=not keep_driver):
        seen_senser: set[int] = set()
        wait_cb = (lambda: ensure_service_mode_driver_ready(seen_senser)) if is_windows_host() else None
        driver_ctx, backend, sh = open_service_session(force=force, on_wait_senser=wait_cb)
        try:
            if need_build:
                fw_dir = resolve_fw_lib_dir(None)
                fw_ok = bool(
                    fw_dir
                    and (fw_dir / "libc-2.11.2.so").is_file()
                    and (fw_dir / "libdl-2.11.2.so").is_file()
                    and (fw_dir / "libpthread-2.11.2.so").is_file()
                )
                if not fw_ok:
                    print("[*] 未检测到本地 A7R3 v3.10 编译依赖库，正在从相机只读初始化...")
                    out_lib_dir = SDK_DIR / "firmware" / "lib"
                    out_lib_dir.mkdir(parents=True, exist_ok=True)
                    for remote_p in ("/lib/libc-2.11.2.so", "/lib/libdl-2.11.2.so", "/lib/libpthread-2.11.2.so"):
                        data = read_camera_file_verified(backend, sh, remote_p)
                        dst = out_lib_dir / Path(remote_p).name
                        dst.write_bytes(data)
                        print(f"[+] 已保存 {dst} ({len(data)} bytes)")

                rc_build = action_build(so_path)
                if rc_build != 0:
                    return rc_build
            else:
                print(f"[*] 使用已有插件产物: {so_path.name} ({so_path.stat().st_size} bytes，跳过编译)")

            validate_so_path(so_path)
            pid = get_im_pid(sh, force=force)
            print(f"[+] 相机主机进程 im.elf PID={pid}")
            if is_addon_running(read_log(sh)):
                print("[*] 检测到旧版实例正在运行，先执行安全无损卸载...")
                safe_quit(sh)
                time.sleep(0.3)

            rc = cmd_deploy(backend, sh, so_path, open_now=False, force=force)
            if rc != 0:
                return rc
            time.sleep(0.3)
            print_hook_summary(read_log(sh))
        finally:
            driver_ctx.__exit__(None, None, None)

    print("\n[+] 一键纯 RAM 注入完成! 请在相机上按 MENU -> 顶栏第 7 个大类 (拓展菜单)。")
    if is_windows_host() and not keep_driver:
        print("[+] 临时 libusb-win32 驱动已全部卸载还原，现在可直接安全拔下 USB 数据线使用相机。")
    return 0


def print_banner(so_path: Path) -> None:
    effective_so = resolve_effective_so(so_path)
    if so_path.exists():
        st = so_path.stat()
        mtime = datetime.datetime.fromtimestamp(st.st_mtime).strftime("%Y-%m-%d %H:%M:%S")
        so_info = f"就绪 ({st.st_size} bytes, 更新于 {mtime})"
    elif effective_so == PREBUILT_SO and PREBUILT_SO.is_file():
        st = PREBUILT_SO.stat()
        so_info = f"随库内置预编译就绪 (prebuilt/{PREBUILT_SO.name}, {st.st_size} bytes)"
    else:
        so_info = "未准备 (一键注入将自动从 Release 拉取)"

    print("=" * 68)
    print("  Sony ILCE-7RM3 (A7R3 v3.10) 原生第 7 大类拓展菜单控制台 (Route A1)")
    print("  [测试开发版] 存在潜在不稳定风险 · 仅写入 /tmp_bt 与 RAM")
    print("=" * 68)
    print(f"  目标插件: {so_path.name} -> {so_info}")
    print("-" * 68)
    print("  [1] 全自动一键注入 (缺依赖自动pip + 内置prebuilt/.so开箱即用 + 自动换驱/部署/还原)")
    print("  [2] 仅部署当前已编译插件 (不自动切换驱动)")
    print("  [3] 查看相机连接与运行状态 / 日志")
    print("  [4] 安全卸载插件并恢复原生钩子 (不重启相机)")
    print("  [5] 重新编译插件 (.so)")
    print("  [6] 编译并部署 (不自动切换驱动)")
    print("  [7] 环境与边界安全自检 (离线检查，无需连接相机)")
    print("  [8] 手动恢复相机原生 USB 驱动 (卸载临时 libusb-win32，恢复 USBSTOR)")
    print("  [9] 从相机只读初始化编译依赖 (/lib 三件套 + 双显载荷)")
    print("  [0] 退出控制台")
    print("-" * 68)


def interactive_loop(so_path: Path, force: bool = False) -> int:
    while True:
        print_banner(so_path)
        try:
            choice = input("请选择操作编号 [0-9]: ").strip()
        except (EOFError, KeyboardInterrupt):
            print("\n已退出。")
            return 0

        if not choice:
            continue
        if choice == "0":
            print("已退出。")
            return 0

        print("")
        try:
            if choice == "1":
                action_one_click(so_path, force=force)
            elif choice == "2":
                action_deploy(so_path, force=force)
            elif choice == "3":
                action_status(force=force)
            elif choice == "4":
                action_quit(force=force)
            elif choice == "5":
                action_build(so_path)
            elif choice == "6":
                action_update(so_path, force=force)
            elif choice == "7":
                action_check(so_path)
            elif choice == "8":
                action_restore_driver()
            elif choice == "9":
                action_init_camera(force=force)
            else:
                print(f"[!] 无效选项: {choice!r}")
        except KeyboardInterrupt:
            print("\n[!] 操作已被用户中断。")
        except Exception as exc:
            print(format_error(exc))

        print("")
        try:
            input("按回车键返回主菜单...")
        except (EOFError, KeyboardInterrupt):
            print("\n已退出。")
            return 0


def main() -> int:
    configure_utf8_stdio()
    ap = argparse.ArgumentParser(
        description="Sony A7R3 (v3.10) 纯内存拓展菜单控制台程序 (测试开发版)"
    )
    ap.add_argument(
        "action",
        nargs="?",
        choices=(
            "one-click",
            "download-so",
            "restore-driver",
            "deploy",
            "status",
            "log",
            "open",
            "quit",
            "build",
            "update",
            "check",
            "gen-payload",
            "init-camera",
        ),
        help="可选直接执行的子命令；不填则进入交互式菜单",
    )
    ap.add_argument(
        "--from-camera",
        action="store_true",
        help="配合 gen-payload 使用：直接从已连接相机只读读取 viewStlrec.uxc",
    )
    ap.add_argument(
        "--rebuild",
        action="store_true",
        help="配合 one-click 使用：即使 .so 已存在也强制重新编译",
    )
    ap.add_argument(
        "--keep-driver",
        action="store_true",
        help="配合 one-click 使用：注入完成后暂时保留 libusb-win32 驱动以便后续快速调试 status/quit",
    )
    ap.add_argument(
        "--log-tail",
        type=int,
        default=200,
        help="配合 log 使用：只取 /tmp_bt/addon.log 末尾 N 行 (默认 200)",
    )
    ap.add_argument(
        "--log-grep",
        default="",
        help="配合 log 使用：只打印包含该子串的行（如 SDK_PINCH）",
    )
    ap.add_argument(
        "--so",
        type=Path,
        default=DEFAULT_SO,
        help=f"插件 .so 文件路径 (默认: {DEFAULT_SO})",
    )
    ap.add_argument(
        "--force",
        action="store_true",
        help="跳过部分机身型号/PID/库检查（仅限高级开发者调试）",
    )
    args = ap.parse_args()

    try:
        validate_runtime_env()
    except Exception as exc:
        print(format_error(exc))
        return 1

    if args.action is None:
        return interactive_loop(args.so, force=args.force)

    try:
        if args.action == "check":
            return action_check(args.so)
        if args.action == "one-click":
            return action_one_click(args.so, force=args.force, rebuild=args.rebuild, keep_driver=args.keep_driver)
        if args.action == "download-so":
            return action_download_so(args.so)
        if args.action == "restore-driver":
            return action_restore_driver()
        if args.action == "deploy":
            return action_deploy(args.so, force=args.force)
        if args.action == "status":
            return action_status(force=args.force)
        if args.action == "log":
            return action_log(force=args.force, tail_lines=args.log_tail, pattern=args.log_grep)
        if args.action == "open":
            return action_open(force=args.force)
        if args.action == "quit":
            return action_quit(force=args.force)
        if args.action == "build":
            return action_build(args.so)
        if args.action == "update":
            return action_update(args.so, force=args.force)
        if args.action == "gen-payload":
            return action_gen_payload(from_camera=args.from_camera, force=args.force)
        if args.action == "init-camera":
            return action_init_camera(force=args.force)
    except KeyboardInterrupt:
        print("\n[!] 操作已被用户中断。")
        return 130
    except Exception as exc:
        print(format_error(exc))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
