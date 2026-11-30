# Launch the recompiled KAIDO runner against a game ELF (default: <repo>/game/SLPM_660.22).
# Usage: powershell -NoProfile -File scripts/run.ps1 [-Elf <path>]
param([string]$Elf = (Join-Path (Split-Path -Parent $PSScriptRoot) 'game\SLPM_660.22'))
$Elf = (Resolve-Path $Elf).Path
$runDir = Join-Path (Split-Path -Parent $PSScriptRoot) 'build\ps2xRuntime\Release'
Set-Location $runDir
# GS raster backend: "gl" (OpenGL 4.3) or "cpu" (software)
$env:PS2X_GS_BACKEND = 'gl'
# Redirect with native file handles (PowerShell's *> pipes every line through the pipeline, which throttles the game)
Start-Process -FilePath .\ps2EntryRunner.exe -ArgumentList ('"' + $Elf + '"') -RedirectStandardOutput run.log -RedirectStandardError run_err.log -NoNewWindow -Wait
