import { invoke } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";
import { open } from "@tauri-apps/plugin-dialog";

export type BackendEvent = { event: string; data: any };

const listeners = new Set<(e: BackendEvent) => void>();
function emit(e: BackendEvent) {
  listeners.forEach((cb) => cb(e));
}

export function isTauri(): boolean {
  return typeof window !== "undefined" && "__TAURI_INTERNALS__" in window;
}

export function onBackendEvent(cb: (e: BackendEvent) => void): () => void {
  listeners.add(cb);
  if (isTauri()) {
    listen<BackendEvent>("backend-event", (ev) => cb(ev.payload)).catch(() => {});
  }
  return () => listeners.delete(cb);
}

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

const DEMO_STEPS = [
  "请求管理员权限并补齐依赖",
  "校验预编译插件",
  "临时安装 USB 驱动",
  "切入相机服务模式",
  "生成双显载荷",
  "注入插件并校验钩子",
  "还原原生 USBSTOR 驱动",
];

/** Browser-preview fallback: simulates the sidecar so the UI can be
 *  previewed without the Tauri shell. Real hardware methods are disabled. */
async function browserCall(method: string, _params: any): Promise<any> {
  if (method === "ping") return { pong: true, version: "0.1.0 (browser preview)" };
  if (method === "check_env") {
    return {
      python: "browser preview",
      executable: "—",
      items: [
        { name: "预编译插件 .so", ok: true, detail: "466,772 bytes（预览数据）" },
        { name: "LUT 内核模块 a7r3_fl4.ko", ok: true, detail: "40,800 bytes" },
        { name: "默认 18 组滤镜包", ok: true, detail: "38,832 bytes" },
        { name: "Windows 驱动助手", ok: true, detail: "tools/win_driver/wdi-simple.exe" },
        { name: "Python 依赖", ok: true, detail: "浏览器预览模式下为模拟数据" },
      ],
    };
  }
  if (method === "demo") {
    emit({ event: "log", data: { line: "[预览] 模拟运行，不连接相机" } });
    for (let i = 0; i < DEMO_STEPS.length; i++) {
      emit({ event: "step", data: { index: i, status: "active" } });
      emit({ event: "log", data: { line: `[${i + 1}/${DEMO_STEPS.length}] ${DEMO_STEPS[i]}` } });
      await sleep(420);
      emit({ event: "step", data: { index: i, status: "done" } });
    }
    emit({ event: "log", data: { line: "[预览] 模拟完成" } });
    return { demo: true, exit_code: 0 };
  }
  if (method === "lut_scan") {
    return {
      dir: "lut_cubes/",
      exists: true,
      count: 2,
      numpy_available: true,
      cubes: [
        { path: "lut_cubes/示例_slog3.cube", relative: "示例_slog3.cube", name: "示例_slog3.cube", source: "slog3", size: 12345 },
        { path: "lut_cubes/示例_std.cube", relative: "示例_std.cube", name: "示例_std.cube", source: "std", size: 6789 },
      ],
    };
  }
  if (method === "lut_convert") {
    emit({ event: "log", data: { line: "[预览] 模拟转换 .cube -> .zplook（桌面应用中会真实执行 cube_to_zplook.py）" } });
    await sleep(600);
    return { exit_code: 0, mode: _params?.mode ?? "batch", output_path: "build/custom-cubes.zplook（预览）", output_size: 2632 };
  }
  if (method === "sfx_probe") {
    return { format: "MP3", sample_rate: 44100, duration_sec: 1.0, ffmpeg_available: true, name: "tone.mp3（预览）" };
  }
  if (method === "sfx_convert") {
    emit({ event: "log", data: { line: "[预览] 桌面应用中会真实转换为 24 kHz 单声道 16-bit WAV" } });
    await sleep(500);
    return { exit_code: 0, output_path: "build/shutter_sfx/tone__24k.wav（预览）", output_duration_sec: _params?.duration_sec ?? 0.65, preview: true };
  }
  if (method === "status") {
    const hooks: Record<string, boolean> = {};
    for (const k of ["SDK_TAB7_ALIVE", "SDK_TAB7_TEXT_HOOK", "SDK_TAB7_MGR_HOOK", "SDK_TAB7_MLT_HOOK",
      "SDK_TAB7_INSTALLED", "SDK_EV_HOOKS", "SDK_DUAL_HOOKS", "SDK_PB_HOOKS", "SDK_SFX_INSTALL_OK",
      "SDK_MTOUCH_HOOKS", "SDK_MASK_INSTALLED", "SDK_LUT_READY", "SDK_BULB14_READY",
      "SDK_ASPECT43_READY", "SDK_WIFI5G_READY"]) hooks[k] = true;
    return { exit_code: 0, parsed: { connected: true, plugin: "running", pid: 151, model: "ILCE-7RM3", build: "37113_08.2019110603", config_applied: 56, hooks } };
  }
  if (method === "lut_stat") {
    return { exit_code: 0, parsed: { fl4_loaded: true, ready: true, abi: 2, packs: 9, selected: 0, indicators: { bulb14: 1, a43: 0, vid: 1, st: 0 } } };
  }
  if (method === "update_check") {
    return { exit_code: 0, up_to_date: true, latest_sha: "预览", latest_date: "",
      latest_message: "浏览器预览模式：注入文件版本以桌面应用为准", changed: [], total_size: 0 };
  }
  if (method === "update_apply") {
    emit({ event: "log", data: { line: "[预览] 浏览器模式不下载更新，桌面应用中会从 GitHub 拉取最新注入文件。" } });
    return { exit_code: 0, up_to_date: true, updated: [], latest_sha: "预览" };
  }
  if (method === "persistent_entry") {
    emit({ event: "log", data: { line: "[预览] 浏览器模式不连接相机：固化操作（Beta）仅在桌面应用中执行。" } });
    return { exit_code: 0, preview: true, action: _params?.action ?? "check",
      output_tail: "浏览器预览模式：未执行任何相机操作。" };
  }
  if (method === "one_click" || method === "restore_driver") {
    emit({ event: "log", data: { line: "浏览器预览模式无法执行真机注入，请使用桌面应用版本。" } });
    return { exit_code: -1, preview: true };
  }
  return { exit_code: 0, output_tail: "浏览器预览模式：未连接真实后端。" };
}

export async function backendCall(method: string, params: any = {}): Promise<any> {
  if (!isTauri()) return browserCall(method, params);
  return invoke("backend_call", { method, params });
}

export async function pickFile(extensions?: string[]): Promise<string | null> {
  if (!isTauri()) return null;
  const picked = await open({
    multiple: false,
    filters: extensions ? [{ name: "Files", extensions }] : undefined,
  });
  return typeof picked === "string" ? picked : null;
}

export async function pickFolder(): Promise<string | null> {
  if (!isTauri()) return null;
  const picked = await open({ multiple: false, directory: true });
  return typeof picked === "string" ? picked : null;
}
