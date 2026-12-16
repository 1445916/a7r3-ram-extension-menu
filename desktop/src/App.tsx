import { useCallback, useEffect, useRef, useState } from "react";
import { backendCall, isTauri, onBackendEvent, pickFile, pickFolder } from "./api";

type LogLine = { id: number; time: string; text: string; kind: "log" | "ok" | "err" };
type EnvItem = { name: string; ok: boolean; detail: string };
type StepState = "pending" | "active" | "done" | "error";
type FailureInfo = { title: string; reason: string; suggestion: string; step?: number | null };

function explainText(text: string): FailureInfo {
  if (/ffmpeg/i.test(text)) {
    return { title: "电脑还缺一个处理 MP3 的部件",
      reason: "MP3 需要一个解码小工具（FFmpeg），当前电脑上找不到它；WAV 文件则不需要。",
      suggestion: "先把音频转成 WAV 再导入，或者在电脑上装好 FFmpeg 后重试。" };
  }
  if (/\.cube|LUT_3D/i.test(text)) {
    return { title: "这个 .cube 滤镜文件读不懂",
      reason: "它可能不是 3D LUT 文件，或者内容不完整。",
      suggestion: "换一个确认完好的 .cube 文件再试。" };
  }
  if (/not found|找不到|不存在/i.test(text)) {
    return { title: "没找到你要用的文件",
      reason: "选的文件或文件夹不存在了，可能被移动或改名了。",
      suggestion: "重新选择一次文件或文件夹，再试。" };
  }
  if (/start offset|beyond|太短/i.test(text)) {
    return { title: "要用的那段声音不存在或太短",
      reason: "设置的开始时间已经超过了音频长度，或者剩下的内容太短。",
      suggestion: "把「从第几秒开始」改小一点再试。" };
  }
  return { title: "这一步没成功",
    reason: "具体原因在下方日志里。",
    suggestion: "保持相机开机、数据线别动，点重试一次；还不行就把日志发给开发者帮忙看。" };
}
type View = "console" | "lut" | "sfx" | "camera" | "lutstat" | "env";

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
  "Prebuilt plugin .so": { label: "拓展菜单插件本体", okDetail: "已随包带好，这是菜单本体文件", badDetail: "缺了就装不上菜单，请重新安装应用" },
  "LUT kernel module a7r3_fl4.ko": { label: "滤镜核心模块", okDetail: "套滤镜、B门、4:3 等功能要用它", badDetail: "缺了滤镜等功能用不了，请重新安装应用" },
  "Read-only probe a7r3_lut_probe.ko": { label: "滤镜安全检查模块", okDetail: "启动滤镜前自动做安全检查", badDetail: "缺了滤镜会被禁用，请重新安装应用" },
  "Default 18-look pack": { label: "内置 18 种滤镜", okDetail: "开箱就能选的 18 种颜色风格", badDetail: "内置滤镜没了，请重新安装应用" },
  "Log/HLG Rec.709 pack": { label: "Log/HLG 还原滤镜包", okDetail: "拍灰片时一键还原颜色用", badDetail: "缺失时 Log 还原包不可用，请重新安装应用" },
  "Windows driver helper": { label: "Windows 驱动小助手", okDetail: "注入时临时换驱动用，已随包带好", badDetail: "缺了无法自动换驱动，请重新安装应用" },
  "Console tool": { label: "注入工具本体", okDetail: "实际执行注入的程序，已随包带好", badDetail: "缺了无法注入，请重新安装应用" },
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
  const [view, setView] = useState<View>("console");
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
    logBoxRef.current?.scrollIntoView({ behavior: "smooth", block: "center" });
  }

  useEffect(() => {
    logBoxRef.current?.scrollTo({ top: logBoxRef.current.scrollHeight });
  }, [logs]);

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
      applyFailure(f, { kind: "pickFolder" });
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

  async function refreshCameraStatus() {
    if (statusBusy) return;
    setStatusBusy(true);
    try {
      const r = await backendCall("status");
      if (r?.parsed) {
        setCamStatus(r.parsed);
        const p = r.parsed;
        if (r.exit_code !== undefined && r.exit_code !== null && r.exit_code !== 0) {
          const f: FailureInfo = r.failure ?? explainText(r.output_tail ?? "status failed");
          applyFailure(f, { kind: "camera" });
          pushLog(`相机状态：${f.title}`, "err");
        } else {
          clearFailure();
          pushLog(
            p.connected
              ? p.plugin === "running"
                ? "相机状态：插件正在运行"
                : "相机状态：插件还没装进相机"
              : "相机状态：相机还没连上",
            p.connected && p.plugin === "running" ? "ok" : "log",
          );
        }
      } else {
        const f = explainText(r?.output_tail ?? "status failed");
        applyFailure(f, { kind: "camera" });
        pushLog(`相机状态：${f.title}`, "err");
      }
      return r;
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "camera" });
      pushLog(`相机状态：${f.title}`, "err");
      return null;
    } finally {
      setStatusBusy(false);
    }
  }

  async function refreshLutStatus() {
    if (statusBusy) return;
    setStatusBusy(true);
    try {
      const r = await backendCall("lut_stat");
      if (r?.parsed && (r.exit_code === 0 || r.exit_code === undefined)) {
        setLutStatus(r.parsed);
        clearFailure();
        pushLog(
          r.parsed.fl4_loaded ? "滤镜状态：滤镜模块已加载" : "滤镜状态：滤镜模块还没加载",
          r.parsed.fl4_loaded ? "ok" : "log",
        );
      } else {
        const f: FailureInfo = r?.failure ?? explainText(r?.output_tail ?? "lut-stat failed");
        applyFailure(f, { kind: "lutstat" });
        pushLog(`滤镜状态：${f.title}`, "err");
      }
      return r;
    } catch (err) {
      const f = explainText(String(err));
      applyFailure(f, { kind: "lutstat" });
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
    if (r.kind === "reload") { window.location.reload(); return; }
    if (r.kind === "run") return run(r.method, r.label, r.opts);
  }

  function goto(view: View) {
    setView(view);
    if (view === "lut" && cubes === null) scanLut();
    if (view === "camera" && !camStatus) refreshCameraStatus();
    if (view === "lutstat" && !lutStatus) refreshLutStatus();
    if (view === "env" && !envItems) checkEnv();
  }

  const envOkCount = envItems?.filter((i) => i.ok).length ?? 0;
  const envTotal = envItems?.length ?? 0;

  const terminalPanel = (
    <div className="card panel">
      <div className="panel-head"><h2>运行日志</h2><button className="mini" onClick={() => setLogs([])}>清空</button></div>
      <div className="terminal" ref={logBoxRef}>
        {logs.length === 0 && <div className="term-empty">暂无日志。后端事件（进度 / 输出）会实时出现在这里。</div>}
        {logs.map((l) => (
          <div key={l.id} className={`term-line ${l.kind}`}>
            <span className="term-time">{l.time}</span>
            <span className="term-text">{l.text}</span>
          </div>
        ))}
      </div>
    </div>
  );

  const viewTitles: Record<View, string> = {
    console: "一键注入控制台",
    lut: "LUT 转换工作台",
    sfx: "快门音效工作台",
    camera: "相机状态",
    lutstat: "LUT 状态",
    env: "环境检查",
  };
  const viewTitle = viewTitles[view];
  const viewSubs: Record<Exclude<View, "console">, string> = {
    lut: ".cube 滤镜文件 → 相机可用的 .zplook 包（调用仓库自带转换工具）",
    sfx: "MP3 / WAV → 相机支持的 24 kHz 单声道 16-bit WAV",
    camera: "看看拓展插件有没有在相机里跑起来、各项功能是不是都就绪",
    lutstat: "看看滤镜功能现在能不能用、当前套了哪个滤镜",
    env: "真机注入前先自检：缺什么一眼就能看明白",
  };
  const viewSub = view === "console"
    ? (isTauri() ? "界面通过 JSON 协议调用 Python 后端" : "浏览器预览模式：后端为模拟数据，真机功能请用桌面应用")
    : viewSubs[view];

  // ---- 相机状态页的派生文案 ----
  const cam = camStatus;
  const camHero = !cam
    ? { mod: "idle", title: "还没查过相机状态", desc: "点「刷新状态」，看看拓展插件有没有在相机里运行起来。" }
    : !cam.connected
      ? { mod: "bad", title: "相机还没连上", desc: "电脑现在找不到你的相机。请插好直连数据线、打开相机电源，然后再点「刷新状态」试一次。" }
      : cam.plugin === "running"
        ? { mod: "ok", title: "拓展插件正在相机里运行", desc: "插件已经在相机里活着了。下面的清单里标绿的就是正在工作的功能，标灰的是还没就绪的。" }
        : cam.plugin === "not_deployed"
          ? { mod: "idle", title: "插件还没装进相机", desc: "相机连着、但拓展插件还没进去。到「控制台」点「真机一键注入」装好之后，再回来这里确认。" }
          : { mod: "idle", title: "还看不清插件状态", desc: "这次没读清楚插件现在是装好还是没装好。点「刷新状态」再试一次。" };
  const camPluginText = !cam
    ? "还没查过"
    : !cam.connected
      ? "相机未连接"
      : cam.plugin === "running"
        ? "运行中"
        : cam.plugin === "not_deployed"
          ? "还没装进相机"
          : "看不清，刷新再试";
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

  // ---- 控制台「状态摘要」用的几个关键钩子 ----
  const summaryHooks = [
    { key: "SDK_TAB7_INSTALLED", label: "拓展菜单" },
    { key: "SDK_LUT_READY", label: "滤镜 LUT" },
    { key: "SDK_BULB14_READY", label: "B 门高画质" },
  ];
  const summaryPluginText = !cam
    ? ""
    : !cam.connected
      ? "相机未连接"
      : cam.plugin === "running"
        ? "运行中"
        : cam.plugin === "not_deployed"
          ? "还没装进相机"
          : "状态未知";

  return (
    <div className="layout">
      <aside className="sidebar">
        <div className="brand">
          <div className="brand-mark">A7</div>
          <div>
            <div className="brand-title">A7R3 拓展工具</div>
            <div className="brand-sub">Pure-RAM Extension Console</div>
          </div>
        </div>
        <nav className="nav">
          <div className="nav-label">工作台</div>
          <button type="button" className={`nav-item ${view === "console" ? "active" : ""}`} onClick={() => goto("console")}>控制台</button>
          <button type="button" className={`nav-item ${view === "lut" ? "active" : ""}`} onClick={() => goto("lut")}>LUT 转换</button>
          <button type="button" className={`nav-item ${view === "sfx" ? "active" : ""}`} onClick={() => goto("sfx")}>快门音效工作台</button>
          <div className="nav-label">诊断</div>
          <button type="button" className={`nav-item ${view === "camera" ? "active" : ""}`} onClick={() => goto("camera")}>相机状态</button>
          <button type="button" className={`nav-item ${view === "lutstat" ? "active" : ""}`} onClick={() => goto("lutstat")}>LUT 状态</button>
          <button type="button" className={`nav-item ${view === "env" ? "active" : ""}`} onClick={() => goto("env")}>环境检查</button>
        </nav>
        <div className="sidebar-foot">
          <div className="hint">完整手册与小白版见仓库 `docs/` 目录；真机注入前请确认相机为 ILCE-7RM3 v3.10、电量充足。</div>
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
            {connected === null ? "后端连接中…" : connected ? `后端已连接 ${version}` : "后端未连接"}
          </span>
        </header>

        {failure && (
          <section className="failure-card" role="alert">
            <div className="failure-icon">!</div>
            <div className="failure-body">
              <h3>出了点问题：{failure.title}</h3>
              <p>{failure.reason}</p>
              <p className="failure-suggestion"><b>接下来怎么做：</b>{failure.suggestion}</p>
              <div className="hero-actions">
                {lastRetry && (
                  <button type="button" className="btn primary" disabled={running || statusBusy || lutBusy || sfxBusy} onClick={retryFailure}>
                    重试这一步
                  </button>
                )}
                <button type="button" className="btn ghost" onClick={scrollToLogs}>看详细日志</button>
                <button type="button" className="btn ghost" onClick={() => { setFailure(null); setLastRetry(null); }}>收起</button>
              </div>
            </div>
          </section>
        )}

        {view === "console" && (
          <>
            <section className="cards">
              <div className="card stat">
                <div className="card-label">环境就绪项</div>
                <div className="card-value">{envItems ? `${envOkCount} / ${envTotal}` : "—"}</div>
                <div className="card-note">插件、驱动助手、Python 依赖</div>
              </div>
              <div className="card stat">
                <div className="card-label">注入流程</div>
                <div className="card-value">{steps.filter((s) => s === "done").length} / {STEPS.length} 步</div>
                <div className="card-note">最近结果：{lastResult}</div>
              </div>
              <div className="card stat">
                <div className="card-label">运行模式</div>
                <div className="card-value small">{isTauri() ? "桌面应用" : "浏览器预览"}</div>
                <div className="card-note">零环境依赖为目标：运行时全部随包分发</div>
              </div>
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>操作</h2>
                <span className="panel-note">先点「环境检查」，确认没问题后再点真机注入</span>
              </div>
              <div className="actions">
                <button
                  className="btn danger"
                  disabled={running}
                  onClick={() => run("one_click", "真机一键注入", {
                    resetSteps: true,
                    confirmText: "将对已连接的相机执行真机注入（会临时切换驱动并进入服务模式）。请确认：相机为 ILCE-7RM3 v3.10、电量充足、使用直连数据线。继续吗？",
                  })}
                >
                  真机一键注入
                </button>
                <button className="btn" disabled={running} onClick={checkEnv}>环境检查</button>
                <button className="btn" disabled={running || statusBusy} onClick={refreshCameraStatus}>{statusBusy ? "查询中…" : "查询状态"}</button>
                <button className="btn ghost" disabled={running} onClick={() => run("restore_driver", "恢复驱动", { confirmText: "将卸载临时驱动并恢复 Windows 原生 USBSTOR。继续吗？" })}>恢复驱动</button>
                <button className="btn ghost" disabled={running} onClick={() => run("quit_plugin", "卸载插件", { confirmText: "将安全卸载相机内的拓展插件（相机不重启）。继续吗？" })}>卸载插件</button>
              </div>
              <p className="muted" style={{ marginTop: -4, marginBottom: 16 }}>
                小提示：注入完成后临时驱动会保持连接，方便你随时查询状态；全部弄完后点「恢复驱动」，电脑就会换回原厂驱动、能正常当存储卡用了。
              </p>

              <ol className="steps">
                {STEPS.map((name, i) => (
                  <li key={name} className={`step ${steps[i]}`}>
                    <span className="step-index">{steps[i] === "done" ? "✓" : i + 1}</span>
                    <span>{name}</span>
                    {steps[i] === "active" && <span className="spinner" />}
                  </li>
                ))}
              </ol>
            </section>

            <section className="grid-2">
              <div className="card panel">
                <div className="panel-head"><h2>状态摘要</h2></div>
                {cam ? (
                  <>
                    <div className={`big-status ${cam.connected && cam.plugin === "running" ? "ok" : !cam.connected ? "bad" : "idle"}`}>
                      {summaryPluginText}
                    </div>
                    <ul className="status-list">
                      {summaryHooks.map((h) => {
                        const on = !!camHooks[h.key];
                        return (
                          <li key={h.key}>
                            <span>{h.label}</span>
                            <span className="status-note">
                              <span className={`badge ${on ? "ok" : "idle"}`}>{on ? "✓ 正常" : "未就绪"}</span>
                            </span>
                          </li>
                        );
                      })}
                    </ul>
                    <div className="hero-actions">
                      <button type="button" className="btn" onClick={() => goto("camera")}>查看相机状态详情</button>
                    </div>
                  </>
                ) : (
                  <>
                    <p className="muted" style={{ lineHeight: 1.7 }}>
                      还没查过相机现在的状态。去「相机状态」页刷新一次，就能看到插件装没装好、各项功能能不能用。
                    </p>
                    <div className="hero-actions">
                      <button type="button" className="btn" onClick={() => goto("camera")}>去查看相机状态</button>
                    </div>
                  </>
                )}
              </div>
              {terminalPanel}
            </section>
          </>
        )}

        {view === "lut" && (
          <>
            <section className="card panel">
              <div className="panel-head">
                <h2>把 `.cube` 滤镜批量打包给相机（整包转换）</h2>
                <button className="btn" disabled={lutBusy} onClick={scanLut}>重新扫描 lut_cubes/</button>
              </div>
              <p className="muted">
                先把 `.cube` 文件放进仓库的 `lut_cubes/` 文件夹（也可以按 `std/`、`slog2/`、`slog3/`、`hlg/` 建子目录分类），
                再点下面的转换。转换需要电脑装有 `numpy`（缺失时日志会提示安装命令）。
              </p>
              {cubes === null ? (
                <p className="muted">尚未扫描到文件。</p>
              ) : cubes.length === 0 ? (
                <p className="muted">`lut_cubes/` 里还没有 `.cube` 文件 — 放好后点「重新扫描」。</p>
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
                  重新生成内置 Log/HLG 还原包到 build/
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
                    <div>转换没成功：{lutResult.failure?.title ?? lutResult.error}</div>
                    {lutResult.failure && <div className="muted">{lutResult.failure.reason} 接下来怎么做：{lutResult.failure.suggestion}</div>}
                  </>
                ) : `完成：${lutResult.output_path}（${fmtSize(lutResult.output_size)}）`}
                {!lutResult.error && <div className="muted">接下来把生成的文件拷到 SD 卡 `/LUT/`，在相机菜单里点「刷新SD卡LUT包 → 切换 LUT 包」即可使用。</div>}
              </div>
            )}
            {terminalPanel}
          </>
        )}

        {view === "sfx" && (
          <>
            <section className="card panel">
              <div className="panel-head"><h2>选择声音文件（MP3 / WAV 都可以）</h2></div>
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
                WAV 输入直接在程序内部处理；MP3 需要电脑上能找到 FFmpeg（找不到时会提示）。输出固定为相机支持的格式：
                24 kHz、单声道、16-bit WAV，快门音建议 0.65 秒以内（最长别超过约 1.3 秒，超了相机端会自动截断）。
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
                  {sfxBusy ? "转换中…" : "转换成相机支持的 WAV"}
                </button>
              </div>
            </section>

            {sfxResult && (
              <div className={`result-box ${sfxResult.error ? "err" : "ok"}`}>
                {sfxResult.error ? (
                  <>
                    <div>转换没成功：{sfxResult.failure?.title ?? sfxResult.error}</div>
                    {sfxResult.failure && <div className="muted">{sfxResult.failure.reason} 接下来怎么做：{sfxResult.failure.suggestion}</div>}
                  </>
                ) : (
                  <>
                    <div>完成：{sfxResult.output_path}</div>
                    <div className="muted">
                      规格：{sfxResult.sample_rate} Hz · {sfxResult.channels} 声道 · {sfxResult.bits}-bit ·
                      时长 {sfxResult.output_duration_sec} 秒 · 文件大小 {fmtSize(sfxResult.output_size)}
                      {sfxResult.truncated ? " · 已按设置时长裁剪" : ""}
                    </div>
                    <div className="muted">下一步：把这个 WAV 拷到存储卡根目录的 `SHUTTER_SFX/` 文件夹，在相机「快门音效设置」里刷新列表、选择并试听。</div>
                  </>
                )}
              </div>
            )}
            {terminalPanel}
          </>
        )}

        {view === "camera" && (
          <>
            <section className={`hero-status ${camHero.mod}`}>
              <h2>{camHero.title}</h2>
              <p>{camHero.desc}</p>
              <div className="hero-actions">
                <button type="button" className="btn primary" disabled={statusBusy} onClick={refreshCameraStatus}>
                  {statusBusy ? "刷新中…" : "刷新状态"}
                </button>
              </div>
              <p className="muted" style={{ marginTop: 10 }}>
                查询时程序会自动临时连接相机：换上临时驱动 → 切到服务模式 → 读取状态 → 自动换回原厂驱动，第一次约 1–2 分钟（之后可能更快）。这期间请保持数据线连接、不要动相机；查完相机恢复普通存储模式属正常现象。
              </p>
            </section>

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
                <div className="card-note">{cam?.connected || !cam ? "拓展插件在相机里的情况" : "先把相机连上，再看这一项"}</div>
              </div>
              <div className="card stat">
                <div className="card-label">卡上设置已读回</div>
                <div className="card-value small">{cam && typeof cam.config_applied === "number" ? `${cam.config_applied} 项` : "—"}</div>
                <div className="card-note">插件读到的相机设置数量</div>
              </div>
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>各项功能清单</h2>
                <span className="panel-note">绿勾「正常」= 这个功能已经就绪；灰色「未就绪」= 还没起来</span>
              </div>
              {!cam ? (
                <p className="muted">还没拿到数据。点上方「刷新状态」，这里就会逐项列出每项功能现在正不正常。</p>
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
            {terminalPanel}
          </>
        )}

        {view === "lutstat" && (
          <>
            <section className="cards">
              <div className="card stat">
                <div className="card-label">滤镜模块</div>
                <div className="card-value small">{!lut ? "—" : lut.fl4_loaded ? "已加载" : "未加载"}</div>
                <div className="card-note">{!lut ? "还没查过，先点下面的刷新" : lut.ready ? "已经准备好套滤镜" : "还没准备好套滤镜，先确认插件已装好"}</div>
              </div>
              <div className="card stat">
                <div className="card-label">滤镜包数量</div>
                <div className="card-value">{lut && lut.packs !== undefined && lut.packs !== null ? lut.packs : "—"}</div>
                <div className="card-note">相机里能选的滤镜包个数</div>
              </div>
              <div className="card stat">
                <div className="card-label">当前滤镜</div>
                <div className="card-value small">{!lut ? "—" : lut.selected ? `编号 ${lut.selected}` : "未套具体风格"}</div>
                <div className="card-note">{lut?.selected ? "相机菜单里当前选中的滤镜编号" : "现在没有套具体风格，等于原样出片"}</div>
              </div>
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>各项开关现在是开还是关</h2>
                <span className="panel-note">「开」= 这个功能已经打开；「关」= 还没打开</span>
              </div>
              {!lut ? (
                <p className="muted">还没拿到数据。点下面的「刷新 LUT 状态」再看。</p>
              ) : (
                <ul className="status-list">
                  {lutIndicators.map((it) => (
                    <li key={it.key}>
                      <span>{it.label}当前</span>
                      <span className="status-note">
                        <span className={`badge ${it.on ? "ok" : "idle"}`}>{it.on ? "开" : "关"}</span>
                      </span>
                    </li>
                  ))}
                  <li>
                    <span>接口版本</span>
                    <span className="status-note">{lutAbiText}{lut.abi === 1 ? "（建议用新版）" : ""}</span>
                  </li>
                </ul>
              )}
              <div className="hero-actions">
                <button type="button" className="btn primary" disabled={statusBusy} onClick={refreshLutStatus}>
                  {statusBusy ? "刷新中…" : "刷新 LUT 状态"}
                </button>
                <button type="button" className="btn ghost" onClick={() => goto("lut")}>去 LUT 转换工作台</button>
              </div>
              <p className="muted" style={{ marginTop: 10 }}>
                点刷新时程序会自动临时连接相机查询（约 1–2 分钟，查完自动换回原厂驱动），请保持数据线连接、不要动相机。
              </p>
            </section>
            {terminalPanel}
          </>
        )}

        {view === "env" && (
          <>
            <section className={`hero-status ${!envItems ? "idle" : envCriticalOk ? "ok" : "bad"}`}>
              <h2>
                {!envItems
                  ? "还没检查过环境"
                  : envCriticalOk
                    ? "环境没问题，可以进行真机注入"
                    : "还缺东西，先处理下面标红的项目"}
              </h2>
              <p>
                {!envItems
                  ? "点「重新检查环境」，逐项看看电脑里的必需部件是不是都齐了。"
                  : envCriticalOk
                    ? `关键的 ${envCritical.length} 项都就绪了，电脑这边已经准备好。把相机连好、确认电量充足，就可以去控制台点「真机一键注入」。`
                    : "关键部件还没齐，直接注入可能会失败。下面标红、写着「需处理」的项目先补好，再重新检查一次。"}
              </p>
              <div className="hero-actions">
                <button type="button" className="btn primary" disabled={running} onClick={checkEnv}>重新检查环境</button>
              </div>
            </section>

            <section className="card panel">
              <div className="panel-head">
                <h2>逐项检查清单</h2>
                {envItems && <span className="panel-note">{envOkCount} / {envTotal} 项就绪</span>}
              </div>
              {!envItems ? (
                <p className="muted">还没检查过。点上方「重新检查环境」就会逐项列出来。</p>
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
            {terminalPanel}
          </>
        )}
      </main>
    </div>
  );
}
