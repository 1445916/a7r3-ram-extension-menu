# Assemble desktop/bundle-resources/ in the layout the packaged app expects:
#   bundle-resources/
#     backend/a7r3-sidecar.exe (+ _internal/)   <- frozen sidecar (PyInstaller onedir)
#     tools/...                                  <- real tool scripts (run via sidecar dispatch)
#     prebuilt/...                               <- plugin/LUT binaries
#     src/...                                    <- sources for optional --rebuild
#     lut_cubes/, requirements.txt, docs/*.md
# Run this before `npm run tauri build`. Rebuilds the sidecar only when missing
# (pass -RebuildSidecar to force).
param([switch]$RebuildSidecar)

$ErrorActionPreference = 'Stop'
$desktopDir = $PSScriptRoot
$repoRoot = Split-Path -Parent $desktopDir
$stage = Join-Path $desktopDir 'bundle-resources'
$sidecarExe = Join-Path $desktopDir 'backend\dist\a7r3-sidecar\a7r3-sidecar.exe'

if ($RebuildSidecar -or -not (Test-Path $sidecarExe)) {
    Write-Host '[*] Building sidecar first...'
    & (Join-Path $desktopDir 'backend\build_sidecar.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'sidecar build failed' }
}

if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage -Force | Out-Null

function Copy-Tree($src, $dst) {
    robocopy $src $dst /E /XD __pycache__ /XF *.pyc /NFL /NDL /NJH /NJS /NC /NS /NP | Out-Null
    if ($LASTEXITCODE -gt 7) { throw "robocopy failed for $src (exit $LASTEXITCODE)" }
}

Write-Host '[*] Copying sidecar onedir...'
Copy-Tree (Join-Path $desktopDir 'backend\dist\a7r3-sidecar') (Join-Path $stage 'backend')
Copy-Item (Join-Path $desktopDir 'backend\run_guarded.py') (Join-Path $stage 'backend\run_guarded.py')
Write-Host '[*] Copying tools/ (scripts run as real files via the frozen interpreter)...'
Copy-Tree (Join-Path $repoRoot 'tools') (Join-Path $stage 'tools')
Write-Host '[*] Copying prebuilt/ and src/...'
Copy-Tree (Join-Path $repoRoot 'prebuilt') (Join-Path $stage 'prebuilt')
Copy-Tree (Join-Path $repoRoot 'src') (Join-Path $stage 'src')
Copy-Tree (Join-Path $repoRoot 'lut_cubes') (Join-Path $stage 'lut_cubes')
New-Item -ItemType Directory -Path (Join-Path $stage 'docs') -Force | Out-Null
Copy-Item (Join-Path $repoRoot 'docs\OPERATION_MANUAL.md') (Join-Path $stage 'docs') -ErrorAction SilentlyContinue
Copy-Item (Join-Path $repoRoot 'docs\OPERATION_MANUAL_BEGINNER.md') (Join-Path $stage 'docs') -ErrorAction SilentlyContinue
Copy-Item (Join-Path $repoRoot 'docs\PERSISTENT_ENTRY_GUIDE.md') (Join-Path $stage 'docs') -ErrorAction SilentlyContinue
Copy-Item (Join-Path $repoRoot 'requirements.txt') (Join-Path $stage 'requirements.txt') -ErrorAction SilentlyContinue
Copy-Item (Join-Path $repoRoot '.env.example') (Join-Path $stage '.env.example') -ErrorAction SilentlyContinue
Copy-Item (Join-Path $repoRoot '一键注入拓展菜单.bat') (Join-Path $stage '一键注入拓展菜单.bat') -ErrorAction SilentlyContinue
Copy-Item (Join-Path $repoRoot '启动拓展菜单工具.bat') (Join-Path $stage '启动拓展菜单工具.bat') -ErrorAction SilentlyContinue
Copy-Item (Join-Path $repoRoot '打包自定义LUT.bat') (Join-Path $stage '打包自定义LUT.bat') -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path (Join-Path $stage 'build') -Force | Out-Null

$total = (Get-ChildItem $stage -Recurse -File | Measure-Object Length -Sum).Sum
Write-Host ('[+] bundle-resources ready: {0} ({1:N1} MB)' -f $stage, ($total / 1MB))
Write-Host '    Next: npm run tauri build'
