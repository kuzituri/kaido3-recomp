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
if ($Config -eq 'RelWithDebInfo') { Copy-Item (Join-Path $bin 'ps2EntryRunner.pdb') $Out }
Copy-Item (Join-Path $repo 'run.bat') $Out

# run_fps.bat: same as run.bat, with the per-second [FPS] log written to run_err.log.
@"
@echo off
rem Same as run.bat, but also logs [FPS] lines (one per second) to run_err.log.
set "PS2X_FPS_LOG=1"
call "%~dp0run.bat" %*
"@ | Set-Content -Encoding ascii (Join-Path $Out 'run_fps.bat')
"commit $commit, config $Config, built $((Get-Item (Join-Path $bin 'ps2EntryRunner.exe')).LastWriteTime)" |
    Set-Content -Encoding ascii (Join-Path $Out 'BUILD_INFO.txt')

$zip = "$Out.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $Out '*') -DestinationPath $zip
Write-Output "package: $Out"
Write-Output "zip:     $zip ($([math]::Round((Get-Item $zip).Length / 1MB, 1)) MB)"
