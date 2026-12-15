fn main() {
    // Brand the exe as always requesting administrator privileges: the
    // one-click flow temporarily swaps USB drivers (wdi-simple/pnputil),
    // which requires elevation. The child Python sidecar inherits the
    // elevated token. The Common-Controls v6 dependency must be kept
    // because the app uses Tauri dialog APIs.
    let windows = tauri_build::WindowsAttributes::new()
        .app_manifest(include_str!("windows-app-manifest.xml"));
    let attrs = tauri_build::Attributes::new().windows_attributes(windows);
    tauri_build::try_build(attrs).expect("failed to run build script");
}
