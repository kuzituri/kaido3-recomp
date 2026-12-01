# Copy the built runner into a self-contained folder (and zip) that can be moved to another PC.
# Usage: powershell -NoProfile -File scripts/package.ps1 [-Out <folder>] [-Config Release|RelWithDebInfo]
# The package holds ps2EntryRunner.exe (+ .pdb for RelWithDebInfo), its DLLs, run.bat and run_fps.bat.
# Game files and memory cards are NOT copied: on the target PC put the disc files in a game\ folder
# next to run.bat (or pass the ELF path to run.bat). mc0\ and mc1\ are created at runtime.
param(
    [string]$Out = '',
    [ValidateSet('Release', 'RelWithDebInfo')][string]$Config = 'Release'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$bin  = Join-Path $repo "build\ps2xRuntime\$Config"
if (-not (Test-Path (Join-Path $bin 'ps2EntryRunner.exe'))) { throw "ps2EntryRunner.exe not found in $bin" }
$commit = (& git -C $repo rev-parse --short HEAD).Trim()
if (-not $Out) { $Out = Join-Path $repo "dist\kaido3-$Config-$commit" }

if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Copy-Item (Join-Path $bin 'ps2EntryRunner.exe') $Out
Copy-Item (Join-Path $bin '*.dll') $Out
$pdb = Join-Path $bin 'ps2EntryRunner.pdb'
if (Test-Path $pdb) { Copy-Item $pdb $Out } # symbol names for the PS2X_PROFILE_* sampler
Copy-Item (Join-Path $repo 'run.bat') $Out
# Remote test harness: the watcher runs on the test PC (run_watch.bat) and takes requests from remote\.
Copy-Item (Join-Path $repo 'run_watch.bat') $Out
Copy-Item (Join-Path $repo 'scripts\haswell_watch.ps1') $Out
New-Item -ItemType Directory -Force -Path (Join-Path $Out 'remote') | Out-Null
Copy-Item (Join-Path $repo 'scripts\remote_README.txt') (Join-Path $Out 'remote\README.txt')

# run_fps.bat: same as run.bat, with the per-second [FPS] log written to run_err.log.
@"
@echo off
rem Same as run.bat, but also logs [FPS] lines (one per second) to run_err.log.
set "PS2X_FPS_LOG=1"
call "%~dp0run.bat" %*
"@ | Set-Content -Encoding ascii (Join-Path $Out 'run_fps.bat')
# run_profile.bat: FPS log plus a sampling profile. Usage: run_profile.bat <delay s> <seconds> [ELF] [cpu|gl]
@"
@echo off
rem FPS log plus the sampling profiler. Usage: run_profile.bat <delay seconds> <sample seconds> [ELF] [cpu|gl]
rem Example (copyright screen): run_profile.bat 4 8
rem The [PROFILE] report goes to run_err.log once sampling ends. Keep ps2EntryRunner.pdb next to the exe.
set "PS2X_FPS_LOG=1"
rem With no arguments it profiles the opening movie: 25 s after start, for 8 s.
set "PS2X_PROFILE_DELAY=%~1"
set "PS2X_PROFILE_SECONDS=%~2"
if "%PS2X_PROFILE_DELAY%"=="" set "PS2X_PROFILE_DELAY=25"
if "%PS2X_PROFILE_SECONDS%"=="" set "PS2X_PROFILE_SECONDS=8"
call "%~dp0run.bat" %3 %4
"@ | Set-Content -Encoding ascii (Join-Path $Out 'run_profile.bat')
"commit $commit, config $Config, built $((Get-Item (Join-Path $bin 'ps2EntryRunner.exe')).LastWriteTime)" |
    Set-Content -Encoding ascii (Join-Path $Out 'BUILD_INFO.txt')

$zip = "$Out.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $Out '*') -DestinationPath $zip
Write-Output "package: $Out"
Write-Output "zip:     $zip ($([math]::Round((Get-Item $zip).Length / 1MB, 1)) MB)"
