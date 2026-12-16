<#
.SYNOPSIS
  Daily sync between this repo's two remotes:
    gitea  (http://192.168.0.192:3000/admin/a7r3-ram-extension-menu.git) = full mirror, incl. private/firmware
    origin (GitHub) = code branches only, NEVER private/*
  Default: fetch both, push gitea --all + --tags.
  Add -PushGitHub to also push feat/native-tab7-a1 to GitHub (named branch only).
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\sync_remotes.ps1
  powershell -ExecutionPolicy Bypass -File tools\sync_remotes.ps1 -PushGitHub
#>
param([switch]$PushGitHub)

$ErrorActionPreference = "Stop"
$repo = Split-Path $PSScriptRoot -Parent

git -C $repo fetch gitea
git -C $repo fetch origin
git -C $repo push gitea --all
git -C $repo push gitea --tags

if ($PushGitHub) {
  # Hard guard: only the named code branch may ever go to GitHub.
  git -C $repo push origin feat/native-tab7-a1
  Write-Host "Pushed feat/native-tab7-a1 to GitHub (origin)."
} else {
  Write-Host "Gitea synced. GitHub untouched (use -PushGitHub to publish the code branch)."
}
