# Build the PyInstaller onedir sidecar (desktop/backend/dist/a7r3-sidecar/).
# Development-machine requirements: Python 3.10+ with the repo deps installed
# (pip install -r requirements.txt). End users do NOT need Python: the frozen
# sidecar embeds the interpreter, and when the bundled tools re-exec each
# other via sys.executable the frozen exe dispatches to runpy (see sidecar.py).
param([switch]$Clean)

$ErrorActionPreference = 'Stop'
$backendDir = $PSScriptRoot
$desktopDir = Split-Path -Parent $backendDir
$repoRoot = Split-Path -Parent $desktopDir
Set-Location $repoRoot

python -m PyInstaller --version *> $null
if ($LASTEXITCODE -ne 0) {
    Write-Host '[*] PyInstaller not found, installing (build machine only)...'
    python -m pip install pyinstaller
    if ($LASTEXITCODE -ne 0) { throw 'pip install pyinstaller failed' }
}

$pyinstallerArgs = @(
    '-m', 'PyInstaller',
    '--noconfirm',
    '--onedir',
    '--console',
    '--name', 'a7r3-sidecar',
    '--distpath', (Join-Path $backendDir 'dist'),
    '--workpath', (Join-Path $backendDir 'build-work'),
    '--specpath', $backendDir,
    '--paths', (Join-Path $repoRoot 'tools'),
    '--paths', (Join-Path $repoRoot 'tools\vendor'),
    '--collect-all', 'usb',
    '--collect-all', 'keystone',
    '--collect-all', 'Cryptodome',
    '--collect-all', 'numpy',
    '--collect-all', 'pmca',
    '--hidden-import', 'deploy_ram',
    '--hidden-import', 'build_addon',
    '--hidden-import', 'build_lut_kmod',
    '--hidden-import', 'win_usb_driver',
    '--hidden-import', 'env_config',
    '--hidden-import', 'gen_dual_hud_payload',
    '--hidden-import', 'gen_md3_assets',
    '--hidden-import', 'cube_to_zplook',
    '--hidden-import', 'ram_loader.build_mem_writer',
    '--hidden-import', 'ram_loader.build_show_hex',
    '--hidden-import', 'ram_loader.build_ram_tools',
    '--hidden-import', 'ram_loader.terminal_shell',
    (Join-Path $backendDir 'sidecar.py')
)
if ($Clean) { $pyinstallerArgs = @('-m', 'PyInstaller', '--clean', '--noconfirm') + $pyinstallerArgs[3..($pyinstallerArgs.Count - 1)] }

# Bundle the libusb user-mode DLLs into _internal: PyUSB finds backends by
# scanning PATH, and the frozen bootloader does not put _internal itself on
# PATH (sidecar.py adds it at startup). libusb0.dll matches the libusb-win32
# kernel driver the temp-driver flow binds; libusb-1.0.dll is the fallback
# backend for WinUSB-bound devices.
$libusb0 = Get-ChildItem "$env:SystemRoot\System32\DriverStore\FileRepository\usbd480_libusb.inf_amd64_*\amd64\libusb0.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
if ($libusb0) {
    Write-Host "[*] Bundling libusb0.dll from $($libusb0.FullName)"
    $pyinstallerArgs = $pyinstallerArgs[0..($pyinstallerArgs.Count - 2)] + @('--add-binary', "$($libusb0.FullName);.") + $pyinstallerArgs[-1]
} else {
    Write-Warning 'libusb0.dll not found in DriverStore; frozen USB enumeration may fail after driver restore'
}
# NOTE: deliberately do NOT bundle libusb-1.0.dll. PyUSB tries the libusb1
# (WinUSB) backend first; if that DLL loads, enumeration finds the camera
# but open fails with "Access denied" because the temp driver is
# libusb-win32 (libusb0). With only libusb0.dll present, PyUSB falls
# through to the libusb0 backend, which matches the bound driver.

Write-Host '[*] Building sidecar (PyInstaller onedir)...'
python @pyinstallerArgs
if ($LASTEXITCODE -ne 0) { throw "PyInstaller failed with exit code $LASTEXITCODE" }

$exe = Join-Path $backendDir 'dist\a7r3-sidecar\a7r3-sidecar.exe'
if (-not (Test-Path $exe)) { throw "sidecar exe not produced: $exe" }
$size = (Get-ChildItem (Join-Path $backendDir 'dist\a7r3-sidecar') -Recurse -File | Measure-Object Length -Sum).Sum
Write-Host ('[+] Sidecar built: dist/a7r3-sidecar/a7r3-sidecar.exe ({0:N1} MB total)' -f ($size / 1MB))
