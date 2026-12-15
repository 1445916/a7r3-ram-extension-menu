// Prevent a console window on Windows in release builds.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use serde_json::{json, Value};
use std::collections::HashMap;
use std::io::{BufRead, BufReader, Write};
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, Command, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{mpsc, Arc, Mutex};
use tauri::{AppHandle, Emitter, Manager};

/// Owns the Python sidecar child process and the pending-request map.
/// Protocol: newline-delimited JSON on the child's stdin/stdout.
struct Backend {
    stdin: Arc<Mutex<ChildStdin>>,
    pending: Arc<Mutex<HashMap<u64, mpsc::Sender<Value>>>>,
    next_id: AtomicU64,
    child: Arc<Mutex<Child>>,
}

fn find_repo_root() -> PathBuf {
    if let Ok(root) = std::env::var("A7R3_REPO_ROOT") {
        let p = PathBuf::from(root);
        if p.join("tools/a7r3_addon_console.py").exists() {
            return p;
        }
    }
    let mut starts: Vec<PathBuf> = Vec::new();
    if let Ok(cwd) = std::env::current_dir() {
        starts.push(cwd);
    }
    if let Ok(exe) = std::env::current_exe() {
        starts.push(exe);
    }
    for start in starts {
        let mut dir: Option<&Path> = Some(start.as_path());
        for _ in 0..8 {
            match dir {
                Some(d) => {
                    if d.join("tools/a7r3_addon_console.py").exists() {
                        return d.to_path_buf();
                    }
                    dir = d.parent();
                }
                None => break,
            }
        }
    }
    PathBuf::from(".")
}

fn python_command() -> Command {
    if let Ok(py) = std::env::var("A7R3_PYTHON") {
        return Command::new(py);
    }
    // Prefer the `py` launcher on Windows, fall back to `python`.
    #[cfg(windows)]
    {
        return Command::new("py");
    }
    #[allow(unreachable_code)]
    Command::new("python")
}

fn spawn_backend(app: AppHandle) -> Result<Backend, String> {
    // 1) Packaged layout: frozen sidecar next to the bundled tools/prebuilt trees.
    //    Resource root is the "repo root" the tools expect (tools/, prebuilt/, ...).
    let mut command: Option<Command> = None;
    let mut resource_root: Option<PathBuf> = None;
    if let Ok(resource_dir) = app.path().resource_dir() {
        let exe_name = if cfg!(windows) { "a7r3-sidecar.exe" } else { "a7r3-sidecar" };
        // Tolerate layout variations across bundler versions.
        for candidate in [
            resource_dir.clone(),
            resource_dir.join("bundle-resources"),
            resource_dir.join("_up_/bundle-resources"),
        ] {
            let frozen = candidate.join("backend").join(exe_name);
            if frozen.exists() && candidate.join("tools/a7r3_addon_console.py").exists() {
                let mut cmd = Command::new(&frozen);
                cmd.args(["--root", candidate.to_string_lossy().as_ref()]);
                command = Some(cmd);
                resource_root = Some(candidate);
                break;
            }
        }
    }
    // 2) Development layout: system Python running desktop/backend/sidecar.py.
    let root = if command.is_none() {
        let root = find_repo_root();
        let sidecar = root.join("desktop/backend/sidecar.py");
        if !sidecar.exists() {
            return Err(format!("sidecar not found: {}", sidecar.display()));
        }
        let mut cmd = python_command();
        cmd.args(["-X", "utf8", sidecar.to_string_lossy().as_ref(), "--root", root.to_string_lossy().as_ref()]);
        command = Some(cmd);
        root
    } else {
        resource_root.unwrap_or_else(|| find_repo_root())
    };
    let _ = &root;
    let mut command = command.expect("spawn plan");
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        command.creation_flags(0x0800_0000); // CREATE_NO_WINDOW: pipes only, no console flash
    }
    let mut child = command
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::inherit())
        .spawn()
        .map_err(|e| format!("failed to start Python sidecar: {e}"))?;

    let stdin = child.stdin.take().ok_or("sidecar stdin missing")?;
    let stdout = child.stdout.take().ok_or("sidecar stdout missing")?;
    let pending: Arc<Mutex<HashMap<u64, mpsc::Sender<Value>>>> =
        Arc::new(Mutex::new(HashMap::new()));
    let pending_reader = Arc::clone(&pending);
    let app_reader = app.clone();

    std::thread::spawn(move || {
        let reader = BufReader::new(stdout);
        for line in reader.lines() {
            let Ok(line) = line else { break };
            let line = line.trim();
            if line.is_empty() {
                continue;
            }
            let Ok(value) = serde_json::from_str::<Value>(line) else {
                continue;
            };
            if value.get("type").and_then(|v| v.as_str()) == Some("response") {
                if let Some(id) = value.get("id").and_then(|v| v.as_u64()) {
                    let sender = pending_reader.lock().unwrap().remove(&id);
                    if let Some(sender) = sender {
                        let _ = sender.send(value);
                    }
                }
            } else {
                // progress / log / ready events go straight to the frontend
                let _ = app_reader.emit("backend-event", value);
            }
        }
    });

    Ok(Backend {
        stdin: Arc::new(Mutex::new(stdin)),
        pending,
        next_id: AtomicU64::new(1),
        child: Arc::new(Mutex::new(child)),
    })
}

#[tauri::command]
async fn backend_call(
    state: tauri::State<'_, Backend>,
    method: String,
    params: Value,
) -> Result<Value, String> {
    let id = state.next_id.fetch_add(1, Ordering::SeqCst);
    let (tx, rx) = mpsc::channel::<Value>();
    state.pending.lock().unwrap().insert(id, tx);
    let request = json!({ "id": id, "method": method, "params": params });
    {
        let mut stdin = state.stdin.lock().unwrap();
        writeln!(stdin, "{request}").map_err(|e| e.to_string())?;
        stdin.flush().map_err(|e| e.to_string())?;
    }
    let response = tauri::async_runtime::spawn_blocking(move || {
        rx.recv().map_err(|_| "sidecar closed the connection".to_string())
    })
    .await
    .map_err(|e| e.to_string())??;
    if response.get("ok").and_then(|v| v.as_bool()) == Some(true) {
        Ok(response.get("result").cloned().unwrap_or(Value::Null))
    } else {
        Err(response
            .get("error")
            .and_then(|v| v.as_str())
            .unwrap_or("sidecar error")
            .to_string())
    }
}

fn main() {
    let app = tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .setup(|app| {
            match spawn_backend(app.handle().clone()) {
                Ok(backend) => {
                    app.manage(backend);
                }
                Err(e) => {
                    eprintln!("backend start failed: {e}");
                }
            }
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![backend_call])
        .build(tauri::generate_context!())
        .expect("error while building the A7R3 desktop app");

    app.run(|app_handle, event| {
        if let tauri::RunEvent::ExitRequested { .. } = event {
            if let Some(state) = app_handle.try_state::<Backend>() {
                if let Ok(mut child) = state.child.lock() {
                    let _ = child.kill();
                    let _ = child.wait();
                }
            }
        }
    });
}
