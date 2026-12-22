import { useCallback, useEffect, useRef, useState } from "react";
import { backendCall, isTauri, onBackendEvent, pickFile, pickFolder } from "./api";

type LogLine = { id: number; time: string; text: string; kind: "log" | "ok" | "err" };
type EnvItem = { name: string; ok: boolean; detail: string };
type StepState = "pending" | "active" | "done" | "error";
type FailureInfo = { title: string; reason: string; suggestion: string; step?: number | null };

function explainText(text: string): FailureInfo {
  if (/ffmpeg/i.test(text)) {
    return { title: "缺少音频解码组件（FFmpeg）",
      reason: "MP3 解码需要 FFmpeg 组件，当前计算机未找到该组件；WAV 文件则无需此组件。",
      suggestion: "请将音频转换为 WAV 后再导入，或安装 FFmpeg 后重试。" };
  }
  if (/\.cube|LUT_3D/i.test(text)) {
    return { title: "无法解析该 .cube 滤镜文件",
      reason: "该文件可能不是有效的 3D LUT 文件，或内容不完整。",
      suggestion: "请更换确认完好的 .cube 文件后重试。" };
  }
  if (/not found|找不到|不存在/i.test(text)) {
    return { title: "未找到所选文件",
      reason: "所选文件或文件夹已不存在，可能已被移动或重命名。",
      suggestion: "请重新选择文件或文件夹后重试。" };
  }
  if (/start offset|beyond|太短/i.test(text)) {
    return { title: "所选音频片段不存在或过短",
      reason: "设置的起始时间已超过音频长度，或剩余片段过短。",
      suggestion: "请减小「从第几秒开始」的设置后重试。" };
  }
  return { title: "操作未成功",
    reason: "具体原因见下方运行日志。",
    suggestion: "请保持相机开机并勿断开数据线后重试；仍失败时，请将日志提供给开发者排查。" };
}
type View = "inject" | "lut" | "sfx" | "diag";

const UPDATE_LABELS: Record<string, string> = {
  "prebuilt/demo_native_tab7_ram.so": "拓展菜单插件本体",
  "prebuilt/a7r3_fl4.ko": "滤镜核心模块",
  "prebuilt/a7r3_lut_probe.ko": "滤镜安全检查模块",
  "prebuilt/default-18.bin": "内置 18 种滤镜",
  "prebuilt/a7r3-log-rec709.zplook": "Log/HLG 还原滤镜包",
  "tools/a7r3_addon_console.py": "注入工具本体",
  "tools/deploy_ram.py": "注入部署脚本",
  "tools/win_usb_driver.py": "USB 驱动脚本",
  "tools/env_config.py": "环境配置脚本",
  "tools/cube_to_zplook.py": "滤镜转换脚本",
  "tools/export_sd_pack.py": "SD 卡打包脚本",
  "tools/win_driver/wdi-simple.exe": "Windows 临时驱动助手",
};

const HOOK_INFO: Record<string, { label: string; desc: string }> = {
  SDK_TAB7_ALIVE: { label: "后台服务", desc: "拓展功能的总开关，正在运行就说明插件活着" },
  SDK_TAB7_TEXT_HOOK: { label: "菜单文字", desc: "菜单标题能正常显示中文" },
  SDK_TAB7_MGR_HOOK: { label: "设置管理", desc: "菜单选项能打开、选择和保存" },
  SDK_TAB7_MLT_HOOK: { label: "第7大类标签", desc: "顶部第7个菜单标签能正常出现和切换" },
  SDK_TAB7_INSTALLED: { label: "拓展菜单", desc: "「拓展菜单」已经挂到相机原厂菜单里" },
  SDK_EV_HOOKS: { label: "曝光拨盘屏蔽", desc: "能挡住误碰曝光拨盘" },
  SDK_DUAL_HOOKS: { label: "水平仪双显", desc: "水平仪和直方图可以一起看" },
  SDK_PB_HOOKS: { label: "回放对焦框", desc: "看照片时能显示对焦位置" },
  SDK_SFX_INSTALL_OK: { label: "快门音效", desc: "自定义快门声音功能就绪" },
  SDK_MTOUCH_HOOKS: { label: "菜单触摸", desc: "用手指点菜单功能就绪" },
  SDK_MASK_INSTALLED: { label: "画幅遮罩", desc: "构图框功能就绪" },
  SDK_LUT_READY: { label: "滤镜 LUT", desc: "套滤镜功能就绪" },
  SDK_BULB14_READY: { label: "B门高画质", desc: "长曝光高画质功能就绪" },
  SDK_ASPECT43_READY: { label: "4:3 画幅", desc: "4:3 拍照选项就绪" },
  SDK_WIFI5G_READY: { label: "5GHz WiFi", desc: "高速无线功能就绪" },
};

const ENV_INFO: Record<string, { label: string; okDetail: string; badDetail: string }> = {
  "Prebuilt plugin .so": { label: "拓展菜单插件本体", okDetail: "已随包带好，这是菜单本体文件", badDetail: "缺失时就装不上菜单，请重新安装应用" },
  "Persistent entry loader": { label: "固化入口加载器（Beta）", okDetail: "固化安装时写入相机的入口库，已随包带好", badDetail: "缺失或版本不一致时固化（Beta）功能不可用，内存注入不受影响，请重新安装应用" },
  "LUT kernel module a7r3_fl4.ko": { label: "滤镜核心模块", okDetail: "套滤镜、B门、4:3 等功能要用它", badDetail: "缺失时滤镜等功能用不了，请重新安装应用" },
  "Read-only probe a7r3_lut_probe.ko": { label: "滤镜安全检查模块", okDetail: "启动滤镜前自动做安全检查", badDetail: "缺失时滤镜会被禁用，请重新安装应用" },
  "Default 18-look pack": { label: "内置 18 种滤镜", okDetail: "开箱就能选的 18 种颜色风格", badDetail: "内置滤镜没了，请重新安装应用" },
  "Log/HLG Rec.709 pack": { label: "Log/HLG 还原滤镜包", okDetail: "拍灰片时一键还原颜色用", badDetail: "缺失时 Log 还原包不可用，请重新安装应用" },
  "Windows driver helper": { label: "Windows 驱动小助手", okDetail: "注入时临时换驱动用，已随包带好", badDetail: "缺失时无法自动换驱动，请重新安装应用" },
  "Console tool": { label: "注入工具本体", okDetail: "实际执行注入的程序，已随包带好", badDetail: "缺失时无法注入，请重新安装应用" },
  "One-click script": { label: "一键注入脚本（桌面版不需要）", okDetail: "命令行版用的脚本", badDetail: "使用桌面应用点按钮注入即可，此项可忽略" },
  "Python package: keystone-engine": { label: "汇编小部件", okDetail: "已打包进应用，你不用自己安装", badDetail: "应用包内部件缺失，请重新安装应用" },
  "Python package: pyusb": { label: "USB 通信部件", okDetail: "已打包进应用，你不用自己安装", badDetail: "应用包内部件缺失，请重新安装应用" },
  "Python package: pycryptodomex": { label: "加密部件", okDetail: "已打包进应用，你不用自己安装", badDetail: "应用包内部件缺失，请重新安装应用" },
};

const STEPS = [
  "请求权限并补齐依赖",
  "校验预编译插件",
  "临时安装驱动",
  "切入服务模式",
  "生成双显载荷",
  "注入并校验钩子",
  "还原原生驱动",
];

const SOURCE_LABELS: Record<string, string> = {
  std: "创意风格",
  slog2: "S-Log2",
  slog3: "S-Log3",
  hlg: "HLG",
};

let logSeq = 0;
function now() {
  return new Date().toLocaleTimeString("zh-CN", { hour12: false });
}
function fmtSize(n?: number) {
  if (n === undefined || n === null) return "—";
  if (n < 1024) return `${n} B`;
  return `${(n / 1024).toFixed(1)} KB`;
}

export default function App() {
  const [view, setView] = useState<View>("inject");
  const [connected, setConnected] = useState<boolean | null>(null);
  const [version, setVersion] = useState("");
  const [logs, setLogs] = useState<LogLine[]>([]);
  const [steps, setSteps] = useState<StepState[]>(STEPS.map(() => "pending"));
  const [envItems, setEnvItems] = useState<EnvItem[] | null>(null);
  const [camStatus, setCamStatus] = useState<any>(null);
  const [lutStatus, setLutStatus] = useState<any>(null);
  const [statusBusy, setStatusBusy] = useState(false);
  const [running, setRunning] = useState(false);
  const [lastResult, setLastResult] = useState<string>("—");
  const [failure, setFailure] = useState<FailureInfo | null>(null);
  const [lastRetry, setLastRetry] = useState<any>(null);
  const logBoxRef = useRef<HTMLDivElement>(null);

  // LUT workbench state
  const [cubes, setCubes] = useState<any[] | null>(null);
  const [lutBusy, setLutBusy] = useState(false);
  const [lutResult, setLutResult] = useState<any>(null);
  const [singleCube, setSingleCube] = useState("");
  const [singleSource, setSingleSource] = useState("auto");
  const [singleName, setSingleName] = useState("");
  const [lutDirPath, setLutDirPath] = useState("");

  // Shutter-sound workbench state
  const [sfxPath, setSfxPath] = useState("");
  const [sfxProbe, setSfxProbe] = useState<any>(null);
  const [sfxOutDir, setSfxOutDir] = useState("");
  const [sfxStart, setSfxStart] = useState("0");
  const [sfxDuration, setSfxDuration] = useState("0.65");
  const [sfxGain, setSfxGain] = useState("0");
  const [sfxNormalize, setSfxNormalize] = useState(true);
  const [sfxBusy, setSfxBusy] = useState(false);
  const [sfxResult, setSfxResult] = useState<any>(null);

  // Log drawer + GitHub updater state
  const [logOpen, setLogOpen] = useState(false);
  const [updateInfo, setUpdateInfo] = useState<any>(null);
  const [updateBusy, setUpdateBusy] = useState(false);

  // Persistent-entry (Flash) Beta state — double authorization required
  const [persistBusy, setPersistBusy] = useState(false);
  const [persistAck, setPersistAck] = useState(false);
  const [persistConfirm, setPersistConfirm] = useState("");
  const persistReady = persistAck && persistConfirm.trim() === "确认固化";

  const pushLog = useCallback((text: string, kind: LogLine["kind"] = "log") => {
    setLogs((prev) => [...prev.slice(-299), { id: ++logSeq, time: now(), text, kind }]);
  }, []);

  const applyFailure = useCallback((f: FailureInfo, retry: any) => {
    setFailure(f);
    setLastRetry(retry);
    if (retry?.kind === "run" && typeof f.step === "number" && f.step >= 0) {
      setSteps((prev) => prev.map((s, i) => (i === f.step ? "error" : s)));
    }
  }, []);

  const clearFailure = useCallback(() => {
    setFailure(null);
    setLastRetry(null);
  }, []);

  function scrollToLogs() {
    setLogOpen(true);
    requestAnimationFrame(() => {
      logBoxRef.current?.scrollTo({ top: logBoxRef.current.scrollHeight });
    });
  }

  useEffect(() => {
    if (logOpen) logBoxRef.current?.scrollTo({ top: logBoxRef.current.scrollHeight });
  }, [logs, logOpen]);

  const checkEnv = useCallback(async () => {
    try {
      const r = await backendCall("check_env");
      setEnvItems(r.items ?? []);
      const ok = (r.items ?? []).filter((i: EnvItem) => i.ok).length;
      pushLog(`环境检查完成：${ok}/${(r.items ?? []).length} 项就绪（Python ${r.python ?? "?"}）`);
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "env" });
      pushLog(`环境检查：${f.title}`, "err");
    }
  }, [pushLog, applyFailure]);

  async function checkUpdate(manual = false) {
    setUpdateBusy(true);
    try {
      const r = await backendCall("update_check", { force: manual });
      setUpdateInfo(r);
      if (r?.exit_code === 1) {
        const f: FailureInfo = r.failure ?? explainText(r.output_tail ?? "update check failed");
        if (manual) applyFailure(f, { kind: "updateCheck" });
      } else if (manual) {
        pushLog(
          r.up_to_date
            ? "注入文件已经是最新版，不用更新。"
            : `发现新版：${r.changed?.length ?? 0} 个文件可以更新（GitHub 提交 ${r.latest_sha ?? "?"}）。`,
          "ok",
        );
      }
      return r;
    } catch (err) {
      const f = explainText(String(err));
      if (manual) applyFailure(f, { kind: "updateCheck" });
      return null;
    } finally {
      setUpdateBusy(false);
    }
  }

  async function applyUpdate() {
    if (!window.confirm("即将从 GitHub 下载最新注入文件并替换本机旧文件（替换前自动备份，失败自动恢复）。是否继续？")) return;
    setUpdateBusy(true);
    pushLog("—— 下载最新注入文件 ——");
    try {
      const r = await backendCall("update_apply");
      if (r?.exit_code === 1) {
        const f: FailureInfo = r.failure ?? explainText(r.output_tail ?? "update failed");
        applyFailure(f, { kind: "updateApply" });
        pushLog(`更新文件：${f.title}`, "err");
        return r;
      }
      clearFailure();
      pushLog(
        r.up_to_date
          ? "注入文件已经是最新版。"
          : `更新完成：${(r.updated ?? []).length} 个文件已替换为最新版。`,
        "ok",
      );
      await checkUpdate();
      await checkEnv();
      return r;
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "updateApply" });
      pushLog(`更新文件：${f.title}`, "err");
      return null;
    } finally {
      setUpdateBusy(false);
    }
  }

  useEffect(() => {
    const off = onBackendEvent((e) => {
      if (e.event === "log") {
        const line = String(e.data?.line ?? "");
        const kind: LogLine["kind"] = /OK|成功|Done|完成|\[Debug\]|\[6\.\d|\[3\.\d|\[2\.\d|\[1\.\d/.test(line) ? "ok"
          : /error|失败|错误|ERROR|Traceback/i.test(line) ? "err" : "log";
        pushLog(line, kind);
      } else if (e.event === "step") {
        const { index, status } = e.data ?? {};
        setSteps((prev) => prev.map((s, i) => (i === index ? (status as StepState) : s)));
      } else if (e.event === "ready") {
        pushLog("后端（Python sidecar）已就绪，方法：" + (e.data?.methods ?? []).join(", "));
      }
    });
    backendCall("ping")
      .then((r) => {
        setConnected(true);
        setVersion(r?.version ?? "");
        pushLog(`后端连接成功（版本 ${r?.version ?? "?"}）`);
        checkEnv();
        backendCall("update_check")
          .then((u) => {
            setUpdateInfo(u);
            if (u?.changed?.length) {
              pushLog(`发现注入文件新版：${u.changed.length} 个文件可更新，去「状态与更新」页点击「下载更新」。`);
            }
          })
          .catch(() => {});
      })
      .catch((err) => {
        setConnected(false);
        const f = explainText(String(err));
        applyFailure({ title: "应用内部连接失败", reason: "界面和后台程序没能连上，可能是程序文件损坏或被杀毒软件拦截。", suggestion: "先关掉本应用重新打开一次；还不行就重新安装应用。" }, { kind: "reload" });
        pushLog(`后端连接：${f.title}`, "err");
      });
    return off;
  }, [checkEnv, pushLog]);

  async function run(method: string, label: string, opts?: { confirmText?: string; resetSteps?: boolean; params?: any }) {
    if (opts?.confirmText && !window.confirm(opts.confirmText)) return;
    clearFailure();
    if (opts?.resetSteps) setSteps(STEPS.map(() => "pending"));
    setRunning(true);
    setLastResult("运行中…");
    pushLog(`—— ${label} ——`);
    try {
      const r = await backendCall(method, opts?.params ?? {});
      const code = r?.exit_code;
      if (code !== undefined && code !== null && code !== 0) {
        const f: FailureInfo = r?.failure ?? explainText(r?.output_tail ?? `${label} failed`);
        applyFailure(f, { kind: "run", method, label, opts });
        setLastResult(f.title);
        pushLog(`${label}：${f.title}`, "err");
        return r;
      }
      setLastResult(code === undefined || code === null ? "完成" : "成功完成");
      pushLog(`${label}：完成`, "ok");
      if (r?.output_tail) pushLog(r.output_tail.split("\n").slice(-12).join("\n"));
      if (method === "one_click" || method === "restore_driver" || method === "quit_plugin") {
        pushLog("正在自动验证相机插件状态…");
        await refreshCameraStatus(true);
        await refreshLutStatus(true);
      }
      return r;
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "run", method, label, opts });
      setLastResult(f.title);
      pushLog(`${label}：${f.title}`, "err");
      return null;
    } finally {
      setRunning(false);
    }
  }

  // ---------- LUT workbench ----------
  async function scanLut() {
    setLutBusy(true);
    try {
      const r = await backendCall("lut_scan");
      setCubes(r.cubes ?? []);
      pushLog(`扫描 lut_cubes/：找到 ${r.count ?? 0} 个 .cube（numpy ${r.numpy_available ? "可用" : "不可用"}）`);
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "lutScan" });
      pushLog(`扫描滤镜文件：${f.title}`, "err");
    } finally {
      setLutBusy(false);
    }
  }

  async function convertLut(mode: string, params: any = {}) {
    setLutBusy(true);
    setLutResult(null);
    pushLog(`—— LUT 转换（${mode}）——`);
    try {
      const r = await backendCall("lut_convert", { mode, ...params });
      if (r.exit_code !== undefined && r.exit_code !== null && r.exit_code !== 0) {
        const f: FailureInfo = r.failure ?? explainText(r.output_tail ?? "lut convert failed");
        setLutResult({ error: f.title, failure: f });
        applyFailure(f, { kind: "lutConvert", mode, params });
        pushLog(`滤镜转换：${f.title}`, "err");
      } else {
        clearFailure();
        setLutResult(r);
        pushLog(`滤镜转换完成：${r.output_path ?? ""}（${fmtSize(r.output_size)}）`, "ok");
      }
    } catch (err) {
      const f = explainText(String(err));
      setLutResult({ error: f.title, failure: f });
      applyFailure(f, { kind: "lutConvert", mode, params });
      pushLog(`滤镜转换：${f.title}`, "err");
    } finally {
      setLutBusy(false);
    }
  }

  async function pickSingleCube() {
    try {
      const picked = await pickFile(["cube"]);
      if (picked) setSingleCube(picked);
      else if (!isTauri()) pushLog("浏览器预览模式不能选择本机文件，请在 lut_cubes/ 放好 .cube 后用整包转换，或打开桌面应用选择文件。", "err");
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "pickCube" });
      pushLog(`选择文件：${f.title}`, "err");
    }
  }

  async function pickLutFolder() {
    try {
      const picked = await pickFolder();
      if (picked) setLutDirPath(picked);
      else if (!isTauri()) pushLog("浏览器预览模式不能选择本机文件夹，请打开桌面应用。", "err");
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "pickFolder" });
      pushLog(`选择文件夹：${f.title}`, "err");
    }
  }

  // ---------- Shutter-sound workbench ----------
  async function pickAudio() {
    let picked: string | null = null;
    try {
      picked = await pickFile(["mp3", "wav"]);
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "pickAudio" });
      pushLog(`选择音频文件：${f.title}`, "err");
      return;
    }
    if (!picked) {
      if (!isTauri()) pushLog("浏览器预览模式不能选择本机文件，请打开桌面应用选择 MP3/WAV。", "err");
      return;
    }
    setSfxPath(picked);
    setSfxResult(null);
    try {
      const info = await backendCall("sfx_probe", { path: picked });
      setSfxProbe(info);
      pushLog(`音频信息：${info.format ?? "?"} ${info.sample_rate ?? "?"} Hz ${info.channels ? `${info.channels} 声道 ` : ""}${info.duration_sec ?? "?"} 秒`);
    } catch (err) {
      setSfxProbe(null);
      const f = explainText(String(err));
      applyFailure(f, { kind: "pickAudio" });
      pushLog(`读取音频信息：${f.title}`, "err");
    }
  }

  async function pickOutDir() {
    try {
      const picked = await pickFolder();
      if (picked) setSfxOutDir(picked);
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "pickOutDir" });
      pushLog(`选择输出文件夹：${f.title}`, "err");
    }
  }

  async function convertSfx() {
    if (!sfxPath) {
      pushLog("请先选择一个 MP3 或 WAV 文件。", "err");
      return;
    }
    setSfxBusy(true);
    setSfxResult(null);
    pushLog("—— 快门音效转换 ——");
    try {
      const r = await backendCall("sfx_convert", {
        input_path: sfxPath,
        output_dir: sfxOutDir || undefined,
        start_sec: parseFloat(sfxStart) || 0,
        duration_sec: parseFloat(sfxDuration) || 0.65,
        gain_db: parseFloat(sfxGain) || 0,
        normalize: sfxNormalize,
      });
      if (r.exit_code !== undefined && r.exit_code !== null && r.exit_code !== 0) {
        const f: FailureInfo = r.failure ?? explainText(r.output_tail ?? "sfx convert failed");
        setSfxResult({ error: f.title, failure: f });
        applyFailure(f, { kind: "sfxConvert" });
        pushLog(`声音转换：${f.title}`, "err");
      } else {
        clearFailure();
        setSfxResult(r);
        pushLog(`转换完成：${r.output_path}（${r.output_duration_sec} 秒，峰值 ${r.peak_in} → ${r.peak_out}）`, "ok");
      }
    } catch (err) {
      const f = explainText(String(err));
      setSfxResult({ error: f.title, failure: f });
      applyFailure(f, { kind: "sfxConvert" });
      pushLog(`声音转换：${f.title}`, "err");
    } finally {
      setSfxBusy(false);
    }
  }

  async function refreshCameraStatus(silent = false) {
    if (statusBusy) return;
    setStatusBusy(true);
    try {
      const r = await backendCall("status");
      if (r?.parsed) {
        setCamStatus(r.parsed);
        const p = r.parsed;
        if (r.exit_code !== undefined && r.exit_code !== null && r.exit_code !== 0) {
          const f: FailureInfo = r.failure ?? explainText(r.output_tail ?? "status failed");
          if (!silent) applyFailure(f, { kind: "camera" });
          pushLog(`相机状态：${f.title}`, "err");
        } else {
          clearFailure();
          pushLog(
            p.connected
              ? p.plugin === "running"
                ? "相机状态：插件正在运行"
                : "相机状态：插件尚未装进相机"
              : "相机状态：相机尚未连上",
            p.connected && p.plugin === "running" ? "ok" : "log",
          );
        }
      } else {
        const f = explainText(r?.output_tail ?? "status failed");
        if (!silent) applyFailure(f, { kind: "camera" });
        pushLog(`相机状态：${f.title}`, "err");
      }
      return r;
    } catch (err) {
      const f = explainText(String(err));
      if (!silent) applyFailure(f, { kind: "camera" });
      pushLog(`相机状态：${f.title}`, "err");
      return null;
    } finally {
      setStatusBusy(false);
    }
  }

  async function refreshLutStatus(silent = false) {
    if (statusBusy) return;
    setStatusBusy(true);
    try {
      const r = await backendCall("lut_stat");
      if (r?.parsed && (r.exit_code === 0 || r.exit_code === undefined)) {
        setLutStatus(r.parsed);
        clearFailure();
        pushLog(
          r.parsed.fl4_loaded ? "滤镜状态：滤镜模块已加载" : "滤镜状态：滤镜模块尚未加载",
          r.parsed.fl4_loaded ? "ok" : "log",
        );
      } else {
        const f: FailureInfo = r?.failure ?? explainText(r?.output_tail ?? "lut-stat failed");
        if (!silent) applyFailure(f, { kind: "lutstat" });
        pushLog(`滤镜状态：${f.title}`, "err");
      }
      return r;
    } catch (err) {
      const f = explainText(String(err));
      if (!silent) applyFailure(f, { kind: "lutstat" });
      pushLog(`滤镜状态：${f.title}`, "err");
      return null;
    } finally {
      setStatusBusy(false);
    }
  }

  async function retryFailure() {
    const r = lastRetry;
    if (!r) return;
    clearFailure();
    if (r.kind === "camera") return refreshCameraStatus();
    if (r.kind === "lutstat") return refreshLutStatus();
    if (r.kind === "env") return checkEnv();
    if (r.kind === "lutScan") return scanLut();
    if (r.kind === "lutConvert") return convertLut(r.mode, r.params ?? {});
    if (r.kind === "sfxConvert") return convertSfx();
    if (r.kind === "pickCube") return pickSingleCube();
    if (r.kind === "pickAudio") return pickAudio();
    if (r.kind === "pickFolder") return pickLutFolder();
    if (r.kind === "pickOutDir") return pickOutDir();
    if (r.kind === "persistCheck") return persistentAction("check");
    if (r.kind === "persistInstall") return persistentAction("install");
    if (r.kind === "persistRestore") return persistentAction("restore");
    if (r.kind === "updateCheck") return checkUpdate(true);
    if (r.kind === "updateApply") return applyUpdate();
    if (r.kind === "reload") { window.location.reload(); return; }
    if (r.kind === "run") return run(r.method, r.label, r.opts);
  }

  async function persistentAction(action: "check" | "install" | "restore") {
    if (persistBusy) return;
    const writeActions = action !== "check";
    if (writeActions && !persistReady) {
      pushLog("固化操作需要先完成风险确认。", "err");
      return;
    }
    if (writeActions && !window.confirm(
      action === "restore"
        ? "即将回滚固化入口：删除相机 /etc/ld.so.preload 与 /etc/A7R3PRE.SO（闪存写入操作）。请确认电量充足、数据线连接稳定。是否继续？"
        : "即将执行固化安装：将向相机闪存写入入口库、启用开机预加载并清零 nflasha5 头部 64 字节。安装前会自动备份，前置自检失败将中止写入。固化后仍需冷重启生效。请确认电量充足（建议 50% 以上）、数据线连接稳定。是否继续？",
    )) return;
    setPersistBusy(true);
    clearFailure();
    pushLog(`—— ${action === "check" ? "检查固化状态" : action === "install" ? "执行固化安装" : "回滚固化入口"} ——`);
    try {
      const r = await backendCall("persistent_entry", {
        action,
        approved_flash: writeActions,
      });
      const code = r?.exit_code;
      if (code !== undefined && code !== null && code !== 0) {
        const f: FailureInfo = r?.failure ?? explainText(r?.output_tail ?? "persistent entry failed");
        applyFailure(f, { kind: action === "check" ? "persistCheck" : action === "install" ? "persistInstall" : "persistRestore" });
        pushLog(`${action === "check" ? "检查固化状态" : "固化操作"}：${f.title}`, "err");
        return r;
      }
      pushLog(action === "check" ? "固化状态检查完成。" : "固化操作完成。", "ok");
      if (r?.output_tail) pushLog(r.output_tail.split("\n").slice(-12).join("\n"));
      return r;
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: action === "check" ? "persistCheck" : action === "install" ? "persistInstall" : "persistRestore" });
      pushLog(`固化操作：${f.title}`, "err");
      return null;
    } finally {
      setPersistBusy(false);
    }
  }

  function goto(view: View) {
    setView(view);
    if (view === "lut" && cubes === null) scanLut();
    if (view === "inject" && !envItems) checkEnv();
    if (view === "diag") {
      if (!camStatus) refreshCameraStatus();
      if (!lutStatus) refreshLutStatus();
      if (!envItems) checkEnv();
      if (!updateInfo) checkUpdate();
    }
  }

  const envOkCount = envItems?.filter((i) => i.ok).length ?? 0;
  const envTotal = envItems?.length ?? 0;

  const errCount = logs.filter((l) => l.kind === "err").length;
  const lastLog = logs[logs.length - 1];
  const todayErr = errCount;
  const logDrawer = (
    <div className={`log-drawer ${logOpen ? "open" : ""}`}>
      <button type="button" className="log-bar" onClick={() => setLogOpen(!logOpen)}>
        <span className={`log-dot ${todayErr ? "err" : ""}`} />
        <span className="log-bar-title">运行日志{todayErr ? `（${todayErr} 条出错）` : ""}</span>
        {!logOpen && <span className="log-bar-preview">{lastLog ? lastLog.text.split("\n")[0] : "暂无日志，出错或进度会显示在这里"}</span>}
        <span className="log-bar-toggle">{logOpen ? "收起 ▾" : "展开 ▸"}</span>
      </button>
      {logOpen && (
        <div className="terminal" ref={logBoxRef}>
          {logs.length === 0 && <div className="term-empty">暂无日志。操作的进度和输出会出现在这里。</div>}
          {logs.map((l) => (
            <div key={l.id} className={`term-line ${l.kind}`}>
              <span className="term-time">{l.time}</span>
              <span className="term-text">{l.text}</span>
            </div>
          ))}
          {logs.length > 0 && (
            <div className="log-foot">
              <button type="button" className="btn-text" onClick={() => setLogs([])}>清空日志</button>
            </div>
          )}
        </div>
      )}
    </div>
  );

  const viewTitles: Record<View, string> = {
    inject: "一键注入",
    lut: "滤镜 LUT 转换",
    sfx: "快门声音转换",
    diag: "状态与更新",
  };
  const viewTitle = viewTitles[view];
  const viewSubs: Record<View, string> = {
    inject: "连接相机后一键注入拓展菜单，注入完成后自动验证结果",
    lut: ".cube 滤镜文件转换为相机可用的 .zplook 包",
    sfx: "将 MP3/WAV 音频转换为相机支持的快门音效格式",
    diag: "查看相机与插件状态、电脑环境完整性及注入文件更新情况",
  };
  const viewSub = (view === "inject" && !isTauri())
    ? "浏览器预览模式：真机功能请打开桌面应用"
    : viewSubs[view];

  // ---- 相机状态页的派生文案 ----
  const cam = camStatus;
  const camHero = !cam
    ? { mod: "idle", title: "尚未查询相机状态", desc: "点击「刷新相机状态」，确认拓展插件是否已在相机内运行。" }
    : !cam.connected
      ? { mod: "bad", title: "未检测到相机", desc: "计算机未检测到相机。请确认相机已开机并正确连接直连数据线，然后点击「刷新相机状态」重试。" }
      : cam.plugin === "running"
        ? { mod: "ok", title: "拓展插件正在相机内运行", desc: "拓展插件已在相机内正常运行。下表绿色标记表示功能已就绪，灰色标记表示尚未就绪。" }
        : cam.plugin === "not_deployed"
          ? { mod: "idle", title: "插件尚未安装", desc: "相机已连接，但拓展插件尚未安装。请前往「一键注入」页完成注入后，再返回此处确认。" }
          : { mod: "idle", title: "插件状态未知", desc: "本次未能确认插件安装状态，请点击「刷新相机状态」重试。" };
  const camPluginText = !cam
    ? "尚未查询"
    : !cam.connected
      ? "相机未连接"
      : cam.plugin === "running"
        ? "运行中"
        : cam.plugin === "not_deployed"
          ? "尚未安装"
          : "状态未知";
  const camHookEntries = cam ? Object.entries(HOOK_INFO) : [];
  const camHooks = (cam?.hooks ?? {}) as Record<string, boolean>;

  // ---- LUT 状态页的派生数据 ----
  const lut = lutStatus;
  const lutIndicators: { key: string; label: string; on: boolean }[] = lut
    ? [
        { key: "bulb14", label: "B 门高画质", on: !!lut.indicators?.bulb14 },
        { key: "a43", label: "4:3 画幅", on: !!lut.indicators?.a43 },
        { key: "vid", label: "视频增强总开关", on: !!lut.indicators?.vid },
        { key: "st", label: "STAPLE 追踪", on: !!lut.indicators?.st },
      ]
    : [];
  const lutAbiText = !lut
    ? "—"
    : lut.abi === 2
      ? "新版接口（当前款）"
      : lut.abi === 1
        ? "旧版接口"
        : "未知版本";

  // ---- 环境检查页的结论（关键项判定）----
  const CRITICAL_ENV = [
    "Prebuilt plugin .so",
    "LUT kernel module a7r3_fl4.ko",
    "Windows driver helper",
    "Console tool",
    "Python package: keystone-engine",
    "Python package: pyusb",
    "Python package: pycryptodomex",
  ];
  const envCriticalFound = (envItems ?? []).filter((i) => CRITICAL_ENV.includes(i.name));
  const envCritical =
    envCriticalFound.length > 0
      ? envCriticalFound
      : (envItems ?? []).filter((i) => i.name !== "One-click script" && !i.name.includes("一键注入脚本"));
  const envCriticalOk = envCritical.length > 0 && envCritical.every((i) => i.ok);

  const summaryPluginText = !cam
    ? ""
    : !cam.connected
      ? "相机未连接"
      : cam.plugin === "running"
        ? "运行中"
        : cam.plugin === "not_deployed"
          ? "尚未安装"
          : "状态未知";

  // ---- 注入文件更新的派生状态 ----
  const updateChanged: any[] = updateInfo?.changed ?? [];
  const updateAvailable = !!updateInfo && updateInfo.exit_code !== 1 && !updateInfo.up_to_date && updateChanged.length > 0;
  const injected = steps.filter((s) => s === "done").length;

  return (
    <div className="layout">
      <aside className="sidebar">
        <div className="brand">
          <div className="brand-mark">A7</div>
          <div>
            <div className="brand-title">A7R3 拓展工具</div>
            <div className="brand-sub">纯内存注入 · 无需刷机</div>
          </div>
        </div>
        <nav className="nav">
          <button type="button" className={`nav-item ${view === "inject" ? "active" : ""}`} onClick={() => goto("inject")}>
            <span className="nav-ico">①</span>一键注入
          </button>
          <button type="button" className={`nav-item ${view === "lut" ? "active" : ""}`} onClick={() => goto("lut")}>
            <span className="nav-ico">②</span>滤镜 LUT
          </button>
          <button type="button" className={`nav-item ${view === "sfx" ? "active" : ""}`} onClick={() => goto("sfx")}>
            <span className="nav-ico">③</span>快门声音
          </button>
          <button type="button" className={`nav-item ${view === "diag" ? "active" : ""}`} onClick={() => goto("diag")}>
            <span className="nav-ico">④</span>状态与更新
            {updateAvailable && <span className="nav-badge" title="注入文件有新版">新版</span>}
          </button>
        </nav>
        <div className="sidebar-foot">
          <div className="hint">适用相机：ILCE-7RM3，系统 v3.10。注入前请确认电量充足、用直连数据线。</div>
        </div>
      </aside>

      <main className="main">
        <header className="topbar">
          <div>
            <h1>{viewTitle}</h1>
            <p>{viewSub}</p>
          </div>
          <span className={`pill ${connected ? "ok" : connected === false ? "bad" : ""}`}>
            <span className="dot" />
            {connected === null ? "程序启动中…" : connected ? `运行正常${version ? ` · ${version}` : ""}` : "应用启动失败，请重新启动应用"}
          </span>
        </header>

        {failure && (
          <section className="failure-card" role="alert">
            <div className="failure-icon">!</div>
            <div className="failure-body">
              <h3>操作未成功：{failure.title}</h3>
              <p>{failure.reason}</p>
              <p className="failure-suggestion"><b>处理建议：</b>{failure.suggestion}</p>
              <div className="hero-actions">
                {lastRetry && (
                  <button type="button" className="btn primary" disabled={running || statusBusy || lutBusy || sfxBusy} onClick={retryFailure}>
                    重新尝试
                  </button>
                )}
                <button type="button" className="btn ghost" onClick={scrollToLogs}>查看详细日志</button>
                <button type="button" className="btn ghost" onClick={() => { setFailure(null); setLastRetry(null); }}>收起</button>
              </div>
            </div>
          </section>
        )}

        {view === "inject" && (
          <>
            <section className="overview">
              <div className="ov-card">
                <div className="ov-title">电脑环境</div>
                <div className={`ov-state ${!envItems ? "idle" : envCriticalOk ? "ok" : "bad"}`}>
                  {!envItems ? "尚未检查" : envCriticalOk ? "✓ 必备组件完整" : "✗ 必备组件缺失"}
                </div>
                <button type="button" className="btn small" disabled={running} onClick={() => checkEnv()}>重新检查</button>
              </div>
              <div className="ov-card">
                <div className="ov-title">插件运行状态</div>
                <div className={`ov-state ${cam?.connected && cam.plugin === "running" ? "ok" : "idle"}`}>
                  {cam ? summaryPluginText : "尚未查询"}
                </div>
                <button type="button" className="btn small" disabled={statusBusy} onClick={() => refreshCameraStatus()}>{statusBusy ? "查询中…" : "查询状态"}</button>
              </div>
              <div className="ov-card">
                <div className="ov-title">注入文件版本</div>
                <div className={`ov-state ${updateInfo?.exit_code === 1 || updateAvailable ? "warn" : "ok"}`}>
                  {!updateInfo
                    ? "尚未检查"
                    : updateInfo.exit_code === 1
                      ? "检查未完成"
                      : updateAvailable
                        ? "有新版可更新"
                        : "✓ 已是最新版"}
                </div>
                <button type="button" className="btn small" onClick={() => goto("diag")}>查看更新</button>
              </div>
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>一键注入拓展菜单</h2>
                <span className="panel-note">最近结果：{lastResult}</span>
              </div>
              <button
                type="button"
                className="btn primary big"
                disabled={running || !envCriticalOk}
                onClick={() => run("one_click", "真机一键注入", {
                  resetSteps: true,
                  confirmText: "即将对已连接的相机执行真机注入：此过程会临时切换 USB 驱动并进入服务模式。继续前请确认：相机型号为 ILCE-7RM3 且固件为 v3.10、电量充足、使用直连数据线。是否继续？",
                })}
              >
                {running ? "注入进行中，请勿断开数据线…" : "执行真机注入"}
              </button>
              <p className="block-note">
                {!envItems
                  ? "正在检查电脑环境，检查完成后即可执行注入。"
                  : !envCriticalOk
                    ? "电脑环境尚未就绪，请先点击上方「重新检查」处理标红项目，全部通过后方可注入。"
                    : "注入前请确认：相机型号为 ILCE-7RM3、固件版本为 v3.10、电量充足、使用直连数据线（请勿使用扩展坞），USB 连接模式设为「大容量存储」。注入过程中请保持相机开机，不要断开数据线。"}
              </p>
              <ol className="steps-v">
                {STEPS.map((name, i) => (
                  <li key={name} className={`step-v ${steps[i]}`}>
                    <span className="step-index">{steps[i] === "done" ? "✓" : steps[i] === "error" ? "!" : i + 1}</span>
                    <span className="step-name">{name}</span>
                    {steps[i] === "active" && <span className="spinner" />}
                  </li>
                ))}
              </ol>
              <p className="muted">注入进度 {injected} / {STEPS.length} 步。注入成功后将自动查询相机状态并验证结果。</p>
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>注入结果验证</h2>
                <button type="button" className="btn small" disabled={statusBusy} onClick={() => refreshCameraStatus()}>{statusBusy ? "查询中…" : "重新查询"}</button>
              </div>
              {cam ? (
                <>
                  <div className={`big-status ${cam.connected && cam.plugin === "running" ? "ok" : !cam.connected ? "bad" : "idle"}`}>
                    {summaryPluginText}
                    {cam.connected && cam.plugin === "running" ? "，功能可用" : ""}
                  </div>
                  <div className="hook-grid">
                    {camHookEntries.map(([key, info]) => {
                      const on = !!camHooks[key];
                      return (
                        <div key={key} className="hook-row">
                          <span className="hook-name">{info.label}</span>
                          <span className={`badge ${on ? "ok" : "idle"}`}>{on ? "✓ 正常" : "未就绪"}</span>
                        </div>
                      );
                    })}
                  </div>
                  <p className="muted" style={{ marginTop: 12 }}>
                    {lut
                      ? `滤镜模块${lut.fl4_loaded ? "已加载" : "未加载"}${lut.packs !== undefined && lut.packs !== null ? `，相机内共有 ${lut.packs} 个滤镜包` : ""}。`
                      : "滤镜状态尚未查询，可前往「状态与更新」页查看详情。"}
                  </p>
                </>
              ) : (
                <p className="muted" style={{ lineHeight: 1.7 }}>
                  尚未查询相机状态。注入成功后，此处将自动显示验证结果；也可点击「重新查询」立即确认插件状态（首次查询约需 1–2 分钟，请保持数据线连接，勿操作相机）。
                </p>
              )}
            </section>

            <details className="card panel advanced">
              <summary>高级操作（恢复驱动 / 卸载插件）</summary>
              <div className="actions" style={{ marginTop: 12 }}>
                <button type="button" className="btn" disabled={running} onClick={() => run("restore_driver", "恢复驱动", { confirmText: "即将卸载临时驱动并恢复 Windows 原生 USBSTOR 驱动。是否继续？" })}>恢复驱动</button>
                <button type="button" className="btn" disabled={running} onClick={() => run("quit_plugin", "卸载插件", { confirmText: "即将安全卸载相机内存中的拓展插件（无需重启相机）。是否继续？" })}>卸载插件</button>
              </div>
              <p className="muted">
                注入完成后将保留临时驱动，以便随时查询状态。全部操作完成后点击「恢复驱动」，系统将切换回原厂驱动，相机可正常作为存储设备使用。「卸载插件」仅卸载相机内存中的拓展插件，无需重启相机。
              </p>

              <div className="beta-box">
                <div className="beta-head">
                  <h3>固化入口安装 <span className="beta-tag">Beta</span></h3>
                  <span className="panel-note">写入相机闪存 · 高风险</span>
                </div>
                <p className="muted beta-risk">
                  固化安装将向相机闪存分区（/etc）写入预加载入口，启用开机预加载，并清零 /dev/nflasha5
                  头部 64 字节以禁用 WBI 休眠快启，使拓展菜单支持开机自动加载。默认内存注入不会修改闪存；
                  固化操作可能导致相机无法启动（变砖）、数据丢失或失去官方保修，且仅适用于 ILCE-7RM3 v3.10。
                  安装前将自动完成全盘备份与内存自检，自检失败将中止写入；如需恢复，可在下方「回滚固化入口」。
                  操作前请确保电量充足（建议 50% 以上），过程中请勿断电、断开 USB 或强制关机。
                </p>
                <label className="check-row">
                  <input type="checkbox" checked={persistAck} onChange={(e) => setPersistAck(e.target.checked)} />
                  <span>已完整阅读上述风险，理解可能导致变砖、数据丢失及保修失效，愿意自行承担后果。</span>
                </label>
                <div className="field-row persist-confirm-row">
                  <span className="muted">再次输入「确认固化」以完成授权：</span>
                  <input
                    className="input persist-input"
                    value={persistConfirm}
                    onChange={(e) => setPersistConfirm(e.target.value)}
                    placeholder="确认固化"
                    disabled={persistBusy}
                  />
                </div>
                <div className="actions beta-actions">
                  <button type="button" className="btn" disabled={persistBusy} onClick={() => persistentAction("check")}>
                    {persistBusy ? "处理中…" : "检查固化状态（只读）"}
                  </button>
                  <button type="button" className="btn danger" disabled={persistBusy || !persistReady} onClick={() => persistentAction("install")}>
                    执行固化安装
                  </button>
                  <button type="button" className="btn" disabled={persistBusy || !persistReady} onClick={() => persistentAction("restore")}>
                    回滚固化入口
                  </button>
                </div>
                <p className="muted beta-hint">
                  未完成双重授权时，写入操作按钮不可用。固化完成后请冷重启（拔插电池或关机重启），菜单将显示「一键注入」入口。
                </p>
              </div>
            </details>
          </>
        )}

        {view === "lut" && (
          <>
            <section className="card panel">
              <div className="panel-head">
                <h2>滤镜功能状态</h2>
                <button type="button" className="btn small" disabled={statusBusy} onClick={() => refreshLutStatus()}>{statusBusy ? "查询中…" : "刷新状态"}</button>
              </div>
              <p className="muted" style={{ margin: 0, lineHeight: 1.7 }}>
                {!lut
                  ? "尚未查询。点击「刷新状态」可查看滤镜模块加载情况及滤镜包数量（程序将自动临时连接相机完成查询，约需 1–2 分钟，请勿断开数据线）。"
                  : `滤镜模块${lut.fl4_loaded ? "已加载" : "未加载"}，相机内共有 ${lut.packs ?? "—"} 个滤镜包，当前套用${lut.selected ? `编号 ${lut.selected}` : "未套用具体风格（原样输出）"}。`}
              </p>
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>批量转换（整包打包）</h2>
                <button className="btn" disabled={lutBusy} onClick={scanLut}>重新扫描 lut_cubes/</button>
              </div>
              <p className="muted">
                请先将 `.cube` 文件放入仓库的 `lut_cubes/` 文件夹（可按 `std/`、`slog2/`、`slog3/`、`hlg/` 建立子目录分类），
                再执行转换。转换需要电脑已安装 `numpy` 组件（缺失时日志将提示安装命令）。
              </p>
              {cubes === null ? (
                <p className="muted">尚未扫描到文件。</p>
              ) : cubes.length === 0 ? (
                <p className="muted">`lut_cubes/` 里尚未有 `.cube` 文件 — 放好后点击「重新扫描」。</p>
              ) : (
                <ul className="env-list cube-list">
                  {cubes.map((c) => (
                    <li key={c.path}>
                      <span className="badge source">{SOURCE_LABELS[c.source] ?? c.source}</span>
                      <span className="env-name">{c.relative}</span>
                      <span className="env-detail">{fmtSize(c.size)} · 源空间 {c.source}</span>
                    </li>
                  ))}
                </ul>
              )}
              <div className="actions" style={{ marginTop: 16, marginBottom: 0 }}>
                <button className="btn primary" disabled={lutBusy || !cubes?.length} onClick={() => convertLut("batch")}>
                  打包全部生成 custom-cubes.zplook
                </button>
                <button className="btn ghost" disabled={lutBusy} onClick={() => convertLut("builtin")}>
                  重新生成内置 Log/HLG 还原包
                </button>
              </div>
            </section>

            <section className="card panel">
              <div className="panel-head"><h2>单个 `.cube` / 自选文件夹</h2></div>
              <div className="field-grid">
                <label className="field">
                  <span>单个 .cube 文件</span>
                  <div className="field-row">
                    <input className="input grow" readOnly placeholder="尚未选择" value={singleCube} />
                    <button className="btn" disabled={lutBusy} onClick={pickSingleCube}>选择文件</button>
                  </div>
                </label>
                <label className="field">
                  <span>源空间（留自动即可）</span>
                  <select className="input" value={singleSource} onChange={(e) => setSingleSource(e.target.value)}>
                    <option value="auto">自动识别（按文件名/文件夹）</option>
                    <option value="std">创意风格 std</option>
                    <option value="slog2">S-Log2</option>
                    <option value="slog3">S-Log3</option>
                    <option value="hlg">HLG</option>
                  </select>
                </label>
                <label className="field">
                  <span>显示名称（可选）</span>
                  <input className="input" placeholder="留空则用文件名" value={singleName} onChange={(e) => setSingleName(e.target.value)} />
                </label>
              </div>
              <div className="actions" style={{ marginTop: 14, marginBottom: 0 }}>
                <button className="btn primary" disabled={lutBusy || !singleCube}
                  onClick={() => convertLut("single", { cube_path: singleCube, source: singleSource, name: singleName || undefined })}>
                  转换这个 .cube
                </button>
              </div>

              <div className="field-grid" style={{ marginTop: 18 }}>
                <label className="field">
                  <span>自选文件夹（递归查找里面的 .cube）</span>
                  <div className="field-row">
                    <input className="input grow" readOnly placeholder="尚未选择" value={lutDirPath} />
                    <button className="btn" disabled={lutBusy} onClick={pickLutFolder}>选择文件夹</button>
                  </div>
                </label>
              </div>
              <div className="actions" style={{ marginTop: 14, marginBottom: 0 }}>
                <button className="btn" disabled={lutBusy || !lutDirPath} onClick={() => convertLut("dir", { dir: lutDirPath })}>
                  打包这个文件夹
                </button>
              </div>
            </section>

            {lutResult && (
              <div className={`result-box ${lutResult.error ? "err" : "ok"}`}>
                {lutResult.error ? (
                  <>
                    <div>转换失败：{lutResult.failure?.title ?? lutResult.error}（详细原因及处理建议见上方提示卡）</div>
                  </>
                ) : `完成：${lutResult.output_path}（${fmtSize(lutResult.output_size)}）`}
                {!lutResult.error && <div className="muted">请将生成的文件复制到 SD 卡的 `/LUT/` 目录，并在相机菜单中执行「刷新SD卡LUT包 → 切换 LUT 包」。</div>}
              </div>
            )}
          </>
        )}

        {view === "sfx" && (
          <>
            <section className="card panel">
              <div className="panel-head"><h2>选择音频文件（支持 MP3 / WAV）</h2></div>
              <div className="field-row">
                <input className="input grow" readOnly placeholder="尚未选择音频文件" value={sfxPath} />
                <button className="btn" disabled={sfxBusy} onClick={pickAudio}>选择 MP3 / WAV</button>
              </div>
              {sfxProbe && (
                <div className="kv-grid">
                  <div><span>格式</span><b>{sfxProbe.format ?? "—"}</b></div>
                  <div><span>采样率</span><b>{sfxProbe.sample_rate ? `${sfxProbe.sample_rate} Hz` : "—"}</b></div>
                  <div><span>声道</span><b>{sfxProbe.channels ?? "—"}</b></div>
                  <div><span>时长</span><b>{sfxProbe.duration_sec !== undefined ? `${sfxProbe.duration_sec} 秒` : "—"}</b></div>
                  <div><span>位深</span><b>{sfxProbe.bits ? `${sfxProbe.bits}-bit` : "—"}</b></div>
                  <div><span>解码器</span><b>{sfxProbe.format === "WAV" ? "内置（免装任何东西）" : sfxProbe.ffmpeg_available ? "FFmpeg" : "未找到 FFmpeg"}</b></div>
                </div>
              )}
              <p className="muted">
                WAV 文件由程序内部直接处理；MP3 文件需要电脑上安装有 FFmpeg（未找到时将提示）。输出格式固定为相机支持的规格：
                24 kHz、单声道、16-bit WAV。快门音建议时长在 0.65 秒以内，最长约 1.3 秒，超出部分将在相机端自动截断。
              </p>
            </section>

            <section className="card panel">
              <div className="panel-head"><h2>裁剪与音量</h2></div>
              <div className="field-grid">
                <label className="field">
                  <span>从第几秒开始（跳过开头静音）</span>
                  <input className="input" inputMode="decimal" value={sfxStart} onChange={(e) => setSfxStart(e.target.value)} />
                </label>
                <label className="field">
                  <span>保留时长（秒，默认 0.65，最长 1.30）</span>
                  <input className="input" inputMode="decimal" value={sfxDuration} onChange={(e) => setSfxDuration(e.target.value)} />
                </label>
                <label className="field">
                  <span>音量增益（dB，0 为不变）</span>
                  <input className="input" inputMode="decimal" value={sfxGain} onChange={(e) => setSfxGain(e.target.value)} />
                </label>
                <label className="field">
                  <span>自动归一化峰值</span>
                  <select className="input" value={sfxNormalize ? "on" : "off"} onChange={(e) => setSfxNormalize(e.target.value === "on")}>
                    <option value="on">开（声音太小自动放大到合适音量）</option>
                    <option value="off">关（保持原音量，只做增益）</option>
                  </select>
                </label>
                <label className="field wide">
                  <span>输出文件夹（留空 = 仓库 `build/shutter_sfx/`）</span>
                  <div className="field-row">
                    <input className="input grow" readOnly placeholder="使用默认输出目录" value={sfxOutDir} />
                    <button className="btn" disabled={sfxBusy} onClick={pickOutDir}>选择文件夹</button>
                    {sfxOutDir && <button className="btn ghost" disabled={sfxBusy} onClick={() => setSfxOutDir("")}>恢复默认</button>}
                  </div>
                </label>
              </div>
              <div className="actions" style={{ marginTop: 16, marginBottom: 0 }}>
                <button className="btn primary" disabled={sfxBusy || !sfxPath} onClick={convertSfx}>
                  {sfxBusy ? "转换中…" : "转换为相机支持的 WAV"}
                </button>
              </div>
            </section>

            {sfxResult && (
              <div className={`result-box ${sfxResult.error ? "err" : "ok"}`}>
                {sfxResult.error ? (
                  <>
                    <div>转换失败：{sfxResult.failure?.title ?? sfxResult.error}（详细原因及处理建议见上方提示卡）</div>
                  </>
                ) : (
                  <>
                    <div>完成：{sfxResult.output_path}</div>
                    <div className="muted">
                      规格：{sfxResult.sample_rate} Hz · {sfxResult.channels} 声道 · {sfxResult.bits}-bit ·
                      时长 {sfxResult.output_duration_sec} 秒 · 文件大小 {fmtSize(sfxResult.output_size)}
                      {sfxResult.truncated ? " · 已按设置时长裁剪" : ""}
                    </div>
                    <div className="muted">请将该 WAV 文件复制到存储卡根目录的 `SHUTTER_SFX/` 文件夹，并在相机「快门音效设置」中刷新列表、选择并试听。</div>
                  </>
                )}
              </div>
            )}
          </>
        )}

        {view === "diag" && (
          <>
            <section className="card panel">
              <div className="panel-head">
                <h2>相机状态</h2>
                <button type="button" className="btn small" disabled={statusBusy} onClick={() => refreshCameraStatus()}>{statusBusy ? "查询中…" : "刷新相机状态"}</button>
              </div>
              <div className={`hero-status ${camHero.mod}`}>
                <h2>{camHero.title}</h2>
                <p>{camHero.desc}</p>
              </div>
              <p className="muted" style={{ marginTop: 10 }}>
                查询时程序将自动：加载临时驱动 → 进入服务模式 → 读取状态 → 恢复原厂驱动。首次查询约需 1–2 分钟（后续可能更快），期间请保持数据线连接，勿操作相机；查询结束后相机恢复普通存储模式为正常现象。
              </p>
              <section className="cards cards-4">
                <div className="card stat">
                  <div className="card-label">相机型号</div>
                  <div className="card-value small">{cam?.model ?? "—"}</div>
                  <div className="card-note">你连着的这台相机</div>
                </div>
                <div className="card stat">
                  <div className="card-label">系统版本</div>
                  <div className="card-value small">{cam?.build ?? "—"}</div>
                  <div className="card-note">相机固件的版本号</div>
                </div>
                <div className="card stat">
                  <div className="card-label">主程序运行状态</div>
                  <div className="card-value small">{camPluginText}</div>
                  <div className="card-note">{cam?.connected || !cam ? "拓展插件在相机内的运行情况" : "请先连接相机后查看此项"}</div>
                </div>
                <div className="card stat">
                  <div className="card-label">已读回的设置数量</div>
                  <div className="card-value small">{cam && typeof cam.config_applied === "number" ? `${cam.config_applied} 项` : "—"}</div>
                  <div className="card-note">插件读回的相机设置项数量</div>
                </div>
              </section>
              <div className="panel-head" style={{ marginTop: 16 }}>
                <h2>各项功能清单</h2>
                <span className="panel-note">标记「正常」表示功能已就绪；「未就绪」表示尚未生效</span>
              </div>
              {!cam ? (
                <p className="muted">尚未获取数据。点击上方「刷新相机状态」后，此处将逐项显示各功能状态。</p>
              ) : (
                <div className="hook-grid">
                  {camHookEntries.map(([key, info]) => {
                    const on = !!camHooks[key];
                    return (
                      <div key={key} className={`hook-tile ${on ? "" : "idle"}`}>
                        <div className="hook-head">
                          <span className="hook-name">{info.label}</span>
                          <span className={`badge ${on ? "ok" : "idle"}`}>{on ? "✓ 正常" : "未就绪"}</span>
                        </div>
                        <div className="hook-desc">{info.desc}</div>
                      </div>
                    );
                  })}
                </div>
              )}
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>滤镜状态</h2>
                <span className="row-actions">
                  <button type="button" className="btn small" disabled={statusBusy} onClick={() => refreshLutStatus()}>{statusBusy ? "查询中…" : "刷新滤镜状态"}</button>
                  <button type="button" className="btn small ghost" onClick={() => goto("lut")}>去转换滤镜</button>
                </span>
              </div>
              <p className="muted" style={{ marginTop: 0, lineHeight: 1.7 }}>
                {!lut
                  ? "尚未查询。点击「刷新滤镜状态」可查看滤镜模块加载情况及滤镜包数量（程序将自动临时连接相机完成查询，约需 1–2 分钟，请勿断开数据线）。"
                  : `滤镜模块${lut.fl4_loaded ? "已加载" : "未加载"}${lut.ready ? "，现已可套用滤镜" : "，暂未就绪（请确认插件已安装）"}。`}
              </p>
              <ul className="status-list">
                <li>
                  <span>滤镜模块</span>
                  <span className="status-note"><span className={`badge ${lut?.fl4_loaded ? "ok" : "idle"}`}>{!lut ? "尚未查询" : lut.fl4_loaded ? "已加载" : "未加载"}</span></span>
                </li>
                <li>
                  <span>滤镜包数量</span>
                  <span className="status-note">{lut && lut.packs !== undefined && lut.packs !== null ? `${lut.packs} 个` : "—"}</span>
                </li>
                <li>
                  <span>当前套用的滤镜</span>
                  <span className="status-note">{!lut ? "—" : lut.selected ? `编号 ${lut.selected}` : "未套用（原样输出）"}</span>
                </li>
                {lutIndicators.map((it) => (
                  <li key={it.key}>
                    <span>{it.label}</span>
                    <span className="status-note"><span className={`badge ${it.on ? "ok" : "idle"}`}>{it.on ? "开" : "关"}</span></span>
                  </li>
                ))}
                {lut && (
                  <li>
                    <span>接口版本</span>
                    <span className="status-note">{lutAbiText}{lut.abi === 1 ? "（建议用新版）" : ""}</span>
                  </li>
                )}
              </ul>
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>电脑环境检查</h2>
                <button type="button" className="btn small" disabled={running} onClick={() => checkEnv()}>重新检查环境</button>
              </div>
              <div className={`hero-status ${!envItems ? "idle" : envCriticalOk ? "ok" : "bad"}`}>
                <h2>
                  {!envItems
                    ? "尚未检查环境"
                    : envCriticalOk
                      ? "环境正常，可以执行真机注入"
                      : "组件缺失，请先处理标红项目"}
                </h2>
                <p>
                  {!envItems
                    ? "点击「重新检查环境」，逐项确认电脑上的必备组件是否齐全。"
                    : envCriticalOk
                      ? `关键组件共 ${envCritical.length} 项均已就绪。连接相机并确认电量充足后，即可前往「一键注入」页执行注入。`
                      : "关键组件尚未齐备，直接注入可能失败。请先处理下方标红的「需处理」项目，再重新检查。"}
                </p>
              </div>
              <div className="panel-head" style={{ marginTop: 16 }}>
                <h2>逐项检查清单</h2>
                {envItems && <span className="panel-note">{envOkCount} / {envTotal} 项就绪</span>}
              </div>
              {!envItems ? (
                <p className="muted">尚未检查。点击上方「重新检查环境」将逐项显示检查结果。</p>
              ) : (
                <ul className="status-list">
                  {envItems.map((item) => {
                    const info = ENV_INFO[item.name];
                    const label = info?.label ?? item.name;
                    const detail = item.ok ? (info?.okDetail ?? item.detail) : (info?.badDetail ?? item.detail);
                    return (
                      <li key={item.name}>
                        <span className={`badge ${item.ok ? "ok" : "bad"}`}>{item.ok ? "就绪" : "需处理"}</span>
                        <span>
                          <span className="env-name">{label}</span>
                          {info && <span className="status-sub">文件：{item.name}</span>}
                        </span>
                        <span className="env-detail">{detail}</span>
                      </li>
                    );
                  })}
                </ul>
              )}
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>注入文件更新（自 GitHub 获取最新版本）</h2>
                <span className="row-actions">
                  <button type="button" className="btn small" disabled={updateBusy} onClick={() => checkUpdate(true)}>{updateBusy ? "处理中…" : "检查更新"}</button>
                  <button type="button" className="btn small primary" disabled={updateBusy || !updateAvailable} onClick={() => applyUpdate()}>下载更新</button>
                </span>
              </div>
              {!updateInfo ? (
                <p className="muted" style={{ margin: 0, lineHeight: 1.7 }}>
                  尚未检查。点击「检查更新」后，程序将访问 GitHub 比对注入文件（插件本体、滤镜核心模块、注入脚本）是否为最新版本，无需重新安装应用。
                </p>
              ) : updateInfo.exit_code === 1 ? (
                <p className="muted" style={{ margin: 0, lineHeight: 1.7 }}>
                  上次检查未能连接 GitHub（多为网络问题）。请点击「检查更新」重试；当前版本仍可正常注入，不受影响。
                </p>
              ) : updateInfo.up_to_date ? (
                <p className="muted" style={{ margin: 0, lineHeight: 1.7 }}>
                  当前已是最新版本（GitHub 提交 {updateInfo.latest_sha}{updateInfo.latest_date ? `，${String(updateInfo.latest_date).slice(0, 10)}` : ""}）。
                  {updateInfo.latest_message ? `最新提交说明：${updateInfo.latest_message}` : ""}
                </p>
              ) : (
                <>
                  <p className="muted" style={{ marginTop: 0, lineHeight: 1.7 }}>
                    发现可更新的版本：共 {updateChanged.length} 个文件、{fmtSize(updateInfo.total_size)}（GitHub 提交 {updateInfo.latest_sha}）。
                    点击「下载更新」后将先完成全部下载与校验，再统一替换；失败时自动恢复旧版本。
                  </p>
                  <ul className="status-list">
                    {updateChanged.map((c: any) => (
                      <li key={c.path}>
                        <span>{UPDATE_LABELS[c.path] ?? c.path}</span>
                        <span className="status-note">{fmtSize(c.size)}</span>
                      </li>
                    ))}
                  </ul>
                </>
              )}
              <p className="muted" style={{ marginBottom: 0, marginTop: 10 }}>
                说明：更新仅替换注入文件，应用界面保持不变；替换前旧文件将自动备份。若后续版本更新了界面功能，需重新下载安装包覆盖安装。
              </p>
            </section>
          </>
        )}
        {logDrawer}
      </main>
    </div>
  );
}
