<#
.SYNOPSIS
  Daily sync between this repo's two remotes:
    gitea  (http://192.168.0.192:3000/admin/a7r3-ram-extension-menu.git) = full mirror, incl. private/firmware
    origin (GitHub) = code branches only, NEVER private/*
  Default: fetch both, push gitea --all + --tags.
  Add -PushGitHub to also push feat/native-tab7-a1 to GitHub (named branch only).
  The GitHub push is refused if any commit in that branch's history touches vendor/firmware/.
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
  $branch = "feat/native-tab7-a1"

  # Content guard: a push uploads the whole history, not just the tip, so
  # refuse if ANY commit on the branch has ever touched vendor/firmware/.
  $fwCommits = git -C $repo log --format="%h %s" $branch -- vendor/firmware
  if ($LASTEXITCODE -ne 0) {
    throw "git log failed while checking $branch for firmware; GitHub push aborted."
  }
  if ($fwCommits) {
    Write-Host "Commits on $branch that touch vendor/firmware/:" -ForegroundColor Red
    $fwCommits | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    throw "Sony firmware is in the history of $branch. Rewrite history before pushing to GitHub. Push aborted."
  }

  git -C $repo push origin $branch
  if ($LASTEXITCODE -ne 0) { throw "git push origin $branch failed." }
  Write-Host "Pushed $branch to GitHub (origin)."
} else {
  Write-Host "Gitea synced. GitHub untouched (use -PushGitHub to publish the code branch)."
}
