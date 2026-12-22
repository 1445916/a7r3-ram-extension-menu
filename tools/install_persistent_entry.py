#!/usr/bin/env python3
"""One-click installer/upgrader/checker for A7R3 v3.10 persistent entry.

Flow (install):
  1. Connect to ILCE-7RM3 v3.10 in service mode and print read-only status.
  2. Verify build/a7r3_loader_preload.so matches the pinned SHA-256.
  3. Optionally run a full read-only backup of /dev/nflasha10 (RAM helper only).
  4. Run a RAM-only LD_PRELOAD self-test (zero flash writes).
  5. After explicit confirmation (interactive "YES" or --approved-flash):
     - Write or atomically upgrade /etc/A7R3PRE.SO (verified by read-back MD5).
     - Create /etc/ld.so.preload if absent (never overwrites unexpected content).
     - Back up and zero the first 64 bytes of /dev/nflasha5 (WBI snapshot header)
       so warm-boot hibernation cannot skip /etc/ld.so.preload or overwrite state.
  6. Optionally trigger a cold reboot.

Note: BusyBox v1.13.4 on A7R3 does NOT support `dd conv=notrunc`, `hexdump`, or `od`.
All checks use `dd` + `md5sum`, verified on hardware.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import re
import sys
import time
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
REPO_DIR = TOOLS_DIR.parent
DUMP_DIR = TOOLS_DIR / "camera_dump"
BACKUP_DIR = REPO_DIR / "build" / "camera_dump"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))
if str(DUMP_DIR) not in sys.path:
    sys.path.insert(0, str(DUMP_DIR))

import a7r3_addon_console as con  # noqa: E402
import nf10_backup  # noqa: E402
import preload_write  # noqa: E402

ZERO64_MD5 = hashlib.md5(b"\x00" * 64).hexdigest()  # 3b5d3c7d207e37dceeedd301e35e2e58
PRELOAD_CONTENT_MD5 = hashlib.md5(preload_write.PRE_TEXT).hexdigest()  # b13763903d79b09119859753db505369
NF5_DEV = "/dev/nflasha5"
NF5_TMP = "/tmp_bt/nf5_h64.bin"
MD5_RE = re.compile(r"\b([0-9a-f]{32})\b")


def _extract_md5(text: str) -> str | None:
    m = MD5_RE.search(text or "")
    return m.group(1) if m else None


def check_file_md5(sh, path: str) -> str | None:
    out = sh(f"/bin/busybox md5sum {path} 2>&1 || true", timeout=60)
    if "No such file" in out:
        return None
    return _extract_md5(out)


def check_nflasha5_head64_md5(sh) -> str:
    out = sh(f"/bin/busybox dd if={NF5_DEV} bs=64 count=1 2>/dev/null | /bin/busybox md5sum", timeout=60)
    md5 = _extract_md5(out)
    if not md5:
        raise RuntimeError(f"无法读取 {NF5_DEV} 头部 64 字节 MD5: {out!r}")
    return md5


def read_nflasha5_head64(backend, sh) -> bytes:
    """Dump first 64 B of /dev/nflasha5 into /tmp_bt (tmpfs) and verify MD5 over USB."""
    mounts = sh("/bin/busybox cat /proc/mounts 2>/dev/null || true", timeout=30)
    if " /tmp_bt tmpfs " not in mounts:
        raise RuntimeError("/tmp_bt 不是 tmpfs，拒绝写入临时备份文件")
    want_md5 = check_nflasha5_head64_md5(sh)
    sh(f"/bin/busybox dd if={NF5_DEV} of={NF5_TMP} bs=64 count=1 2>/dev/null", timeout=30)
    sh("/bin/busybox sync", timeout=30)
    try:
        buf = io.BytesIO()
        backend.readFile(NF5_TMP, buf)
        data = buf.getvalue()
        got_md5 = hashlib.md5(data).hexdigest()
        if len(data) != 64 or got_md5 != want_md5:
            raise RuntimeError(
                f"读取 {NF5_DEV} 头部备份校验失败: len={len(data)}, got={got_md5}, want={want_md5}"
            )
        return data
    finally:
        sh(f"/bin/busybox rm -f {NF5_TMP}", timeout=30)


def zero_nflasha5_head64(backend, sh, backup_dir: Path) -> dict:
    """Back up and zero the first 64 bytes of /dev/nflasha5 (WBI header)."""
    before_md5 = check_nflasha5_head64_md5(sh)
    if before_md5 == ZERO64_MD5:
        print(f"[OK] {NF5_DEV} 头部 64 字节已为全零 (md5={ZERO64_MD5})，无需写入。")
        return {"changed": False, "md5": before_md5}

    print(f"[*] 检测到 {NF5_DEV} 头部 64 字节非零 (md5={before_md5})，先读取备份...")
    raw64 = read_nflasha5_head64(backend, sh)
    backup_dir.mkdir(parents=True, exist_ok=True)
    stamp = time.strftime("%Y%m%d_%H%M%S")
    bak_path = backup_dir / f"nflasha5_head64_{stamp}.bin"
    bak_path.write_bytes(raw64)
    print(f"[+] 已备份原 {NF5_DEV} 头部 64 字节 -> {bak_path} (md5={hashlib.md5(raw64).hexdigest()})")

    print(f"[*] 正在清零 {NF5_DEV} 头部 64 字节 (防止 WBI 休眠快照覆盖/跳过 ld.so.preload)...")
    # BusyBox v1.13.4 dd has no conv=notrunc; block devices are never truncated.
    sh(f"/bin/busybox dd if=/dev/zero of={NF5_DEV} bs=64 count=1 2>&1", timeout=60)
    sh("/bin/busybox sync", timeout=60)

    after_md5 = check_nflasha5_head64_md5(sh)
    if after_md5 != ZERO64_MD5:
        raise RuntimeError(
            f"{NF5_DEV} 头部 64 字节清零后回读校验失败: got={after_md5}, want={ZERO64_MD5}"
        )
    print(f"[+] {NF5_DEV} 头部 64 字节清零并回读校验通过 (md5={after_md5})")
    return {"changed": True, "backup": str(bak_path), "before_md5": before_md5, "md5": after_md5}


def verify_local_lib() -> tuple[bytes, str, str]:
    lib_path = preload_write.LIB
    if not lib_path.is_file():
        raise FileNotFoundError(
            f"未找到入口库 {lib_path}。请先运行 tools/build_entry_artifacts.sh preload 构建。"
        )
    data = lib_path.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    md5 = hashlib.md5(data).hexdigest()
    if sha != preload_write.LIB_SHA:
        raise RuntimeError(
            f"入口库 SHA-256 不匹配: got={sha}, expected={preload_write.LIB_SHA}"
        )
    return data, sha, md5


def collect_status(sh, want_lib_md5: str | None = None) -> dict:
    ls_out = sh(
        "/bin/busybox ls -l /etc/ld.so.preload /etc/A7R3PRE.SO /etc/a7r3_off 2>&1 || true",
        timeout=30,
    ).strip()
    lib_md5 = check_file_md5(sh, preload_write.ETC_LIB)
    pre_md5 = check_file_md5(sh, preload_write.ETC_PRE)
    off_exists = any(
        "/etc/a7r3_off" in ln and "No such file" not in ln
        for ln in ls_out.splitlines()
    )
    pre_cat = ""
    if pre_md5 is not None:
        pre_cat = sh(f"/bin/busybox cat {preload_write.ETC_PRE} 2>&1 || true", timeout=30).strip()
    nf5_md5 = check_nflasha5_head64_md5(sh)
    try:
        pid = con.get_im_pid(sh, force=False, require_pid_158=False)
        maps_line = sh(f"/bin/busybox grep A7R3PRE /proc/{pid}/maps 2>/dev/null || true", timeout=30).strip()
    except Exception:
        pid = -1
        maps_line = ""
    deleted = "(deleted)" in maps_line
    return {
        "ls_out": ls_out,
        "lib_md5": lib_md5,
        "lib_matches": (lib_md5 == want_lib_md5) if want_lib_md5 else None,
        "pre_md5": pre_md5,
        "pre_cat": pre_cat,
        "pre_matches": (pre_md5 == PRELOAD_CONTENT_MD5),
        "off_exists": off_exists,
        "nf5_md5": nf5_md5,
        "nf5_is_zero": (nf5_md5 == ZERO64_MD5),
        "im_pid": pid,
        "maps_loaded": bool(maps_line),
        "maps_deleted": deleted,
    }


def print_status(st: dict, want_lib_md5: str | None = None) -> None:
    print("\n--- 相机固化入口现状（只读） ---")
    lib_state = "缺失"
    if st["lib_md5"]:
        if want_lib_md5 and st["lib_md5"] == want_lib_md5:
            lib_state = f"已就绪 (最新 md5={st['lib_md5']})"
        elif want_lib_md5:
            lib_state = f"旧版/不同 (md5={st['lib_md5']}, 目标={want_lib_md5})"
        else:
            lib_state = f"存在 (md5={st['lib_md5']})"
    print(f"  /etc/A7R3PRE.SO   : {lib_state}")

    pre_state = "缺失"
    if st["pre_md5"]:
        if st["pre_matches"]:
            pre_state = f"已启用 (md5={st['pre_md5']}, 内容={st['pre_cat']!r})"
        else:
            pre_state = f"异常内容! (md5={st['pre_md5']}, 内容={st['pre_cat']!r})"
    print(f"  /etc/ld.so.preload: {pre_state}")

    print(f"  /etc/a7r3_off     : {'存在 (已临时禁用!)' if st['off_exists'] else '不存在 (正常)'}")
    print(
        f"  /dev/nflasha5 64B : "
        f"{'全零 (WBI 已禁用，正常)' if st['nf5_is_zero'] else f'非零! (md5={st['nf5_md5']}，需清零防 WBI 覆盖)'}"
    )
    if st["im_pid"] > 0:
        if not st["maps_loaded"]:
            m = "未加载 (需冷重启)"
        elif st["maps_deleted"]:
            m = "已加载旧 inode (deleted，需彻底冷重启!)"
        else:
            m = "已加载当前版本"
        print(f"  im.elf (PID={st['im_pid']:<3}) : {m}")


def print_risk_warning() -> None:
    print(
        "\n============================================================\n"
        "  [高风险操作提醒 / RISK WARNING]\n"
        "============================================================\n"
        "  1. 本工具将修改相机内部闪存分区，存在导致无法开机/变砖、\n"
        "     数据丢失或失去官方保修的风险，后果由操作者自行承担。\n"
        "  2. 仅适用于 Sony ILCE-7RM3（A7R3）固件 v3.10，其他机型/\n"
        "     版本严禁使用。\n"
        "  3. 固化过程会：\n"
        "     - 在 /etc (nflasha10) 写入/更新 A7R3PRE.SO 与 ld.so.preload；\n"
        "     - 将 /dev/nflasha5 头部 64 字节清零以禁用 WBI 休眠快启\n"
        "       （防止热启动跳过 ld.so.preload 或覆盖状态；会先备份原 64B）。\n"
        "  4. /etc/ld.so.preload 会作用于所有新启动的动态链接进程，\n"
        "     请务必先确认服务模式可用并保留好备份文件。\n"
        "  5. 操作前请确保电池电量充足（建议 >50%），过程中切勿断电、\n"
        "     拔出 USB 线或强行关机。\n"
        "============================================================\n"
    )


def confirm_risk_before_start(approved_flag: bool) -> bool:
    if approved_flag:
        return True
    print_risk_warning()
    try:
        ans = input("已阅读并理解上述风险，确认继续执行？请输入大写的 AGREE 并回车（其他输入立即退出）：").strip()
    except EOFError:
        return False
    return ans == "AGREE"


def confirm_flash(prompt: str, approved_flag: bool) -> bool:
    if approved_flag:
        return True
    print(f"\n[!] 即将执行闪存写入操作：{prompt}")
    try:
        ans = input("    二次确认：如确认执行，请输入大写的 YES 并回车（其他任意输入取消）：").strip()
    except EOFError:
        return False
    return ans == "YES"


def cmd_install(args: argparse.Namespace) -> int:
    _, lib_sha, lib_md5 = verify_local_lib()
    print(f"[+] 本地入口库校验通过: {preload_write.LIB} (sha256={lib_sha[:16]}..., md5={lib_md5})")

    driver_ctx, backend, sh = con.open_service_session(force=args.force)
    try:
        st = collect_status(sh, want_lib_md5=lib_md5)
        print_status(st, want_lib_md5=lib_md5)

        if st["pre_md5"] is not None and not st["pre_matches"]:
            print("[!] /etc/ld.so.preload 含非预期内容，拒绝自动覆盖，请人工检查。", file=sys.stderr)
            return 2

        need_lib = st["lib_md5"] is None
        need_upgrade = st["lib_md5"] is not None and st["lib_md5"] != lib_md5
        need_activate = st["pre_md5"] is None
        need_zero_nf5 = not st["nf5_is_zero"]

        if not (need_lib or need_upgrade or need_activate or need_zero_nf5):
            print("\n[+] 相机固化入口已全部就绪（含 /dev/nflasha5 头部 64B 全零），无需任何写入。")
            if st["maps_deleted"] or not st["maps_loaded"]:
                print("[!] 提示：当前 im.elf 尚未加载磁盘上的最新版入口库，请彻底冷重启（或拔插电池）。")
            return 0

        if not args.skip_backup:
            print("\n[*] 步骤 1/4: 完整读回备份 /dev/nflasha10（仅写 /tmp_bt 内存，零闪存写入）...")
            BACKUP_DIR.mkdir(parents=True, exist_ok=True)
            helper = nf10_backup.build_helper(BACKUP_DIR / "helper")
            nf10_backup.upload_helper(sh, helper.read_bytes())
            out_bin = nf10_backup.backup(sh, BACKUP_DIR)
            print(f"[+] nflasha10 备份完成: {out_bin}")
        else:
            print("\n[*] 步骤 1/4: 已跳过 nflasha10 备份 (--skip-backup)")

        print("\n[*] 步骤 2/4: 执行 RAM-only LD_PRELOAD 自检（零闪存写入）...")
        ram_res = preload_write.run_stage(sh, "ram")
        print(f"    ram_md5_ok={ram_res.get('ram_md5_ok')}  ram_run_output={ram_res.get('ram_run_output')}")
        if not ram_res.get("ram_md5_ok") or ram_res.get("ram_run_output") != "PRELOAD_OK":
            print("[!] RAM 自检未通过，中止所有闪存写入！", file=sys.stderr)
            return 3

        actions = []
        if need_lib:
            actions.append("写入 /etc/A7R3PRE.SO")
        elif need_upgrade:
            actions.append("原子替换 /etc/A7R3PRE.SO (upgrade)")
        if need_activate:
            actions.append("创建 /etc/ld.so.preload")
        if need_zero_nf5:
            actions.append("备份并清零 /dev/nflasha5 头部 64 字节（防 WBI 覆盖）")

        if not confirm_flash(" / ".join(actions), args.approved_flash):
            print("[*] 已取消闪存写入。")
            return 0

        print("\n[*] 步骤 3/4: 执行固化写入与 MD5 回读校验...")
        if need_lib:
            r = preload_write.run_stage(sh, "lib")
            print(f"    lib: {r}")
            if not r.get("etc_lib_md5_ok"):
                raise RuntimeError("lib 阶段 MD5 校验失败")
        elif need_upgrade:
            r = preload_write.run_stage(sh, "upgrade")
            print(f"    upgrade: {r}")
            if not r.get("etc_lib_md5_ok"):
                raise RuntimeError("upgrade 阶段 MD5 校验失败")
        else:
            print("    /etc/A7R3PRE.SO 已是最新版本，跳过。")

        if need_activate:
            r = preload_write.run_stage(sh, "activate")
            print(f"    activate: {r}")
            if not r.get("etc_pre_md5_ok"):
                raise RuntimeError("activate 阶段 MD5 校验失败")
        else:
            print("    /etc/ld.so.preload 已启用且内容正确，跳过。")

        print("\n[*] 步骤 4/4: 检查并清零 /dev/nflasha5 头部 64 字节...")
        zero_nflasha5_head64(backend, sh, BACKUP_DIR)

        final_st = collect_status(sh, want_lib_md5=lib_md5)
        print_status(final_st, want_lib_md5=lib_md5)
        print("\n[+] 固化流程全部完成！")

        do_reboot = args.reboot
        if not do_reboot and not args.approved_flash:
            ans = input("是否立即执行冷重启 (/bin/busybox reboot) 使入口生效？[y/N]: ").strip().lower()
            do_reboot = ans == "y"
        if do_reboot:
            print("[*] 正在发送 /bin/busybox reboot ...")
            try:
                sh("/bin/busybox reboot", timeout=15)
            except Exception:
                pass
            print("[+] 已触发重启。开机后进入设置第 7 页查看「一键注入」，点击即可加载 SD 卡 PLUGIN.SO。")
        else:
            print("[!] 请稍后拔插电池或执行 reboot 完成彻底冷重启，之后设置第 7 页原「认证标识」将显示为「一键注入」。")
        return 0
    finally:
        driver_ctx.__exit__(None, None, None)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="A7R3 v3.10 固化入口一键工具（含 nflasha5 64B 清零防 WBI 覆盖）")
    ap.add_argument(
        "action",
        nargs="?",
        default="install",
        choices=("install", "check", "zero-wbi", "restore", "reboot"),
        help="默认 install（自动检测并执行缺失步骤）",
    )
    ap.add_argument("--skip-backup", action="store_true", help="跳过 nflasha10 全盘备份（仅限已有有效备份时）")
    ap.add_argument("--approved-flash", action="store_true", help="跳过交互 YES 确认，直接执行闪存写入")
    ap.add_argument("--reboot", action="store_true", help="install 完成后自动执行 /bin/busybox reboot")
    ap.add_argument("--force", action="store_true", help="忽略 PID/环境告警（谨慎使用）")
    args = ap.parse_args(argv)

    if args.action == "install":
        if not confirm_risk_before_start(args.approved_flash):
            print("[*] 未确认风险提示，已安全退出（未连接相机，未做任何改动）。")
            return 0
        return cmd_install(args)

    if args.action == "check":
        want_md5 = None
        if preload_write.LIB.is_file():
            want_md5 = hashlib.md5(preload_write.LIB.read_bytes()).hexdigest()
        driver_ctx, _, sh = con.open_service_session(force=args.force)
        try:
            print_status(collect_status(sh, want_lib_md5=want_md5), want_lib_md5=want_md5)
            return 0
        finally:
            driver_ctx.__exit__(None, None, None)

    if args.action == "zero-wbi":
        if not confirm_risk_before_start(args.approved_flash):
            print("[*] 未确认风险提示，已安全退出（未连接相机，未做任何改动）。")
            return 0
        driver_ctx, backend, sh = con.open_service_session(force=args.force)
        try:
            if check_nflasha5_head64_md5(sh) == ZERO64_MD5:
                print(f"[OK] {NF5_DEV} 头部 64 字节已为全零 (md5={ZERO64_MD5})。")
                return 0
            if not confirm_flash("备份并清零 /dev/nflasha5 头部 64 字节（防 WBI 覆盖）", args.approved_flash):
                print("[*] 已取消。")
                return 0
            zero_nflasha5_head64(backend, sh, BACKUP_DIR)
            return 0
        finally:
            driver_ctx.__exit__(None, None, None)

    if args.action == "restore":
        if not confirm_risk_before_start(args.approved_flash):
            print("[*] 未确认风险提示，已安全退出（未连接相机，未做任何改动）。")
            return 0
        driver_ctx, _, sh = con.open_service_session(force=args.force)
        try:
            if not confirm_flash("删除 /etc/ld.so.preload 与 /etc/A7R3PRE.SO（回滚固化入口）", args.approved_flash):
                print("[*] 已取消。")
                return 0
            res = preload_write.run_stage(sh, "restore")
            print(res)
            print("[+] 已回滚固化入口；请冷重启彻底卸载。nflasha5 保持全零冷启动仍可正常使用。")
            return 0
        finally:
            driver_ctx.__exit__(None, None, None)

    if args.action == "reboot":
        driver_ctx, _, sh = con.open_service_session(force=args.force)
        try:
            print("[*] 正在发送 /bin/busybox reboot ...")
            try:
                sh("/bin/busybox reboot", timeout=15)
            except Exception:
                pass
            return 0
        finally:
            driver_ctx.__exit__(None, None, None)

    return 2


if __name__ == "__main__":
    raise SystemExit(main())
