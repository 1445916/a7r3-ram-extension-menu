<#
.SYNOPSIS
  Verify extracted firmware assets in vendor\firmware against MANIFEST.sha256.
  Exit 0 = all present and byte-identical. Exit 2 = missing. Exit 3 = hash mismatch.
  Assets live ONLY on the private/firmware branch (Gitea). Extract with:
    git fetch gitea
    git checkout private/firmware -- vendor/firmware
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\check_firmware_assets.ps1
  powershell -ExecutionPolicy Bypass -File tools\check_firmware_assets.ps1 -FirmwareDir D:\path\to\vendor\firmware
#>
param(
  [string]$FirmwareDir = (Join-Path $PSScriptRoot "..\vendor\firmware")
)

$manifest = Join-Path $FirmwareDir "MANIFEST.sha256"
if (-not (Test-Path $manifest)) {
  Write-Host "MISSING: $manifest" -ForegroundColor Red
  Write-Host "Firmware assets not extracted. Run:"
  Write-Host "  git fetch gitea"
  Write-Host "  git checkout private/firmware -- vendor/firmware"
  exit 2
}

$checked = 0; $missing = 0; $bad = 0
foreach ($line in (Get-Content $manifest)) {
  $parts = $line -split '  ', 2
  if ($parts.Count -ne 2) { continue }
  $checked++
  $p = Join-Path $FirmwareDir ($parts[1] -replace '/', '\')
  if (-not (Test-Path $p)) { $missing++; Write-Host "MISSING: $($parts[1])" }
  elseif ((Get-FileHash $p -Algorithm SHA256).Hash.ToLower() -ne $parts[0]) {
    $bad++; Write-Host "MISMATCH: $($parts[1])"
  }
}
Write-Host "checked=$checked missing=$missing mismatch=$bad"
if ($missing -gt 0) { exit 2 }
if ($bad -gt 0) { exit 3 }
Write-Host "firmware assets OK" -ForegroundColor Green
exit 0
