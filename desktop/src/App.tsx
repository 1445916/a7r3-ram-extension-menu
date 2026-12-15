import { useCallback, useEffect, useRef, useState } from "react";
import { backendCall, isTauri, onBackendEvent, pickFile, pickFolder } from "./api";

type LogLine = { id: number; time: string; text: string; kind: "log" | "ok" | "err" };
type EnvItem = { name: string; ok: boolean; detail: string };
type StepState = "pending" | "active" | "done" | "error";
type View = "console" | "lut" | "sfx";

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
  const [running, setRunning] = useState(false);
  const [lastResult, setLastResult] = useState<string>("—");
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
      pushLog(`环境检查失败：${err}`, "err");
    }
  }, [pushLog]);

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
        pushLog(`后端连接失败：${err}`, "err");
      });
    return off;
  }, [checkEnv, pushLog]);

  async function run(method: string, label: string, opts?: { confirmText?: string; resetSteps?: boolean; params?: any }) {
    if (opts?.confirmText && !window.confirm(opts.confirmText)) return;
    if (opts?.resetSteps) setSteps(STEPS.map(() => "pending"));
    setRunning(true);
    setLastResult("运行中…");
    pushLog(`—— ${label} ——`);
    try {
      const r = await backendCall(method, opts?.params ?? {});
      const code = r?.exit_code;
      const text = code === undefined || code === null ? "完成" : code === 0 ? "成功完成" : `退出码 ${code}`;
      setLastResult(text);
      pushLog(`${label}：${text}`, code === 0 || code === undefined ? "ok" : "err");
      if (r?.output_tail) pushLog(r.output_tail.split("\n").slice(-12).join("\n"));
      return r;
    } catch (err) {
      setLastResult("调用失败");
      pushLog(`${label} 调用失败：${err}`, "err");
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
      pushLog(`扫描 LUT 失败：${err}`, "err");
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
      setLutResult(r);
      pushLog(`LUT 转换完成：${r.output_path ?? ""}（${fmtSize(r.output_size)}，退出码 ${r.exit_code}）`,
        r.exit_code === 0 ? "ok" : "err");
    } catch (err) {
      setLutResult({ error: String(err) });
      pushLog(`LUT 转换失败：${err}`, "err");
    } finally {
      setLutBusy(false);
    }
  }

  async function pickSingleCube() {
    const picked = await pickFile(["cube"]);
    if (picked) setSingleCube(picked);
    else if (!isTauri()) pushLog("浏览器预览模式不能选择本机文件，请在 lut_cubes/ 放好 .cube 后用整包转换，或打开桌面应用选择文件。", "err");
  }

  async function pickLutFolder() {
    const picked = await pickFolder();
    if (picked) setLutDirPath(picked);
    else if (!isTauri()) pushLog("浏览器预览模式不能选择本机文件夹，请打开桌面应用。", "err");
  }

  // ---------- Shutter-sound workbench ----------
  async function pickAudio() {
    const picked = await pickFile(["mp3", "wav"]);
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
      pushLog(`读取音频信息失败：${err}`, "err");
    }
  }

  async function pickOutDir() {
    const picked = await pickFolder();
    if (picked) setSfxOutDir(picked);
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
      setSfxResult(r);
      pushLog(`转换完成：${r.output_path}（${r.output_duration_sec} 秒，峰值 ${r.peak_in} → ${r.peak_out}）`, "ok");
    } catch (err) {
      setSfxResult({ error: String(err) });
      pushLog(`转换失败：${err}`, "err");
    } finally {
      setSfxBusy(false);
    }
  }

  function goto(view: View) {
    setView(view);
    if (view === "lut" && cubes === null) scanLut();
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

  const viewTitle = view === "console" ? "一键注入控制台" : view === "lut" ? "LUT 转换工作台" : "快门音效工作台";
  const viewSub = view === "console"
    ? (isTauri() ? "界面通过 JSON 协议调用 Python 后端" : "浏览器预览模式：后端为模拟数据，真机功能请用桌面应用")
    : view === "lut"
      ? ".cube 滤镜文件 → 相机可用的 .zplook 包（调用仓库自带转换工具）"
      : "MP3 / WAV → 相机支持的 24 kHz 单声道 16-bit WAV";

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
          <button type="button" className={`nav-item ${view === "console" ? "active" : ""}`} onClick={() => goto("console")}>控制台</button>
          <button type="button" className={`nav-item ${view === "lut" ? "active" : ""}`} onClick={() => goto("lut")}>LUT 转换</button>
          <button type="button" className={`nav-item ${view === "sfx" ? "active" : ""}`} onClick={() => goto("sfx")}>快门音效工作台</button>
          <div className="nav-sep" />
          <button type="button" className="nav-item" onClick={() => { setView("console"); run("status", "查询相机状态"); }}>相机状态</button>
          <button type="button" className="nav-item" onClick={() => { setView("console"); run("lut_stat", "查询 LUT 状态"); }}>LUT 状态</button>
          <button type="button" className="nav-item" onClick={checkEnv}>环境检查</button>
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
                <span className="panel-note">先点「环境检查」，再点演示或真机注入</span>
              </div>
              <div className="actions">
                <button className="btn primary" disabled={running} onClick={() => run("demo", "演示完整注入流程", { resetSteps: true })}>
                  演示一键注入（不连相机）
                </button>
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
                <button className="btn" disabled={running} onClick={() => run("status", "查询相机状态")}>查询状态</button>
                <button className="btn ghost" disabled={running} onClick={() => run("restore_driver", "恢复驱动", { confirmText: "将卸载临时驱动并恢复 Windows 原生 USBSTOR。继续吗？" })}>恢复驱动</button>
                <button className="btn ghost" disabled={running} onClick={() => run("quit_plugin", "卸载插件", { confirmText: "将安全卸载相机内的拓展插件（相机不重启）。继续吗？" })}>卸载插件</button>
              </div>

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
                <div className="panel-head"><h2>环境检查结果</h2></div>
                {envItems === null ? (
                  <p className="muted">尚未检查，点击上方「环境检查」。</p>
                ) : (
                  <ul className="env-list">
                    {envItems.map((item) => (
                      <li key={item.name}>
                        <span className={`badge ${item.ok ? "ok" : "bad"}`}>{item.ok ? "就绪" : "缺失"}</span>
                        <span className="env-name">{item.name}</span>
                        <span className="env-detail">{item.detail}</span>
                      </li>
                    ))}
                  </ul>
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
                {lutResult.error ? `转换失败：${lutResult.error}` :
                  `完成：${lutResult.output_path}（${fmtSize(lutResult.output_size)}）`}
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
                {sfxResult.error ? `转换失败：${sfxResult.error}` : (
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
      </main>
    </div>
  );
}
