# haswell_run.ps1 - dev side of the remote test harness. Runs one scene on the test PC through the
# share (watcher: haswell_watch.ps1 started there with run_watch.bat), or on this PC with -Local.
# Prints one summary line over the scene's measure window and appends a row to haswell_results.tsv
# (recomp) or haswell_results_v2.tsv (adds CPU columns, all runs).
#
# CPU: process CPU time (user+kernel, all threads of the game process) over its wall time
# (process start to exit, including startup). Shown as % of one core and % of the whole machine.
#
# -Native runs native\kaido_native.exe (the 992-frame boot sequence, --stats) on the test PC instead of
# ps2EntryRunner. It copies the exe to the share when newer, and first sends a probe request to check that
# the watcher is new enough (WATCHER_VERSION >= 2 in done.txt). Restart run_watch.bat there after updating
# haswell_watch.ps1.
#
# Examples (Windows PowerShell 5.1):
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\haswell_run.ps1 -Scene movie -Label gl-a
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\haswell_run.ps1 -Scene menu -Local -AffinityMask 15
#   ... -Scene custom -Seconds 30 -Env @{ PS2X_GS_BACKEND = 'cpu' } -Label cpu-30s
#   ... -Scene copyright -Native -Label native-boot
param(
    [ValidateSet('copyright', 'movie', 'menu', 'home', 'custom')][string]$Scene = 'copyright',
    [int]$Seconds = 0,                       # presets: wall-clock safety net (default 300); custom: exit after this many s
    [hashtable]$Env = @{},                   # extra PS2X_* settings (overrides the preset)
    [string]$Label = '',
    [int]$TimeoutSec = 420,                  # remote: how long to wait for done.txt
    [switch]$Local,                          # run on this PC instead of the share
    [switch]$Native,                         # remote only: run kaido_native.exe (copyright = 992 frames)
    [int]$AffinityMask = 0,                  # local only: ProcessorAffinity mask (0 = unrestricted)
    [string]$Share = '\\H81M-P33\my files\kaido3-test',
    [string]$LocalDir = 'C:\Users\kuzit\source\repos\PS2Recomp\build\ps2xRuntime\Release',
    [string]$Elf = 'C:\Users\kuzit\source\repos\PS2Recomp\game\SLPM_660.22',
    [string]$NativeExe = ''                  # -Native: source exe (default: build\native\Release\kaido_native.exe)
)
$ErrorActionPreference = 'Stop'
$scratch = 'C:\Users\kuzit\AppData\Local\Temp\claude\2d13204daf56b3cd\75eab9e9-8e64-4cf9-83e8-11581c6a4266\scratchpad'
$tsv     = Join-Path $scratch 'haswell_results_v2.tsv'
if ($Native -and $Local) { throw '-Native runs on the test PC only; drop -Local' }
if ($Native -and $Scene -notin @('copyright', 'custom')) { throw '-Native runs the boot sequence: use -Scene copyright (or custom with -Env PS2X_EXIT_AFTER_FRAMES)' }

# Presets: exit at a guest vsync tick (60 per emulated second), measure window [from, to] in vsync.
$presets = @{
    copyright = @{ exit = 840;  from = 30;   to = 830;  env = @{} }
    movie     = @{ exit = 3360; from = 960;  to = 3360; env = @{} }   # exit 960+2400, last 40 s
    menu      = @{ exit = 2700; from = 1900; to = 2700; env = @{ PS2X_INPUT_SCRIPT_VSYNC = '1'; PS2X_INPUT_SCRIPT = '20:start:150' } }
    home      = @{ exit = 3300; from = 2200; to = 3300; env = @{ PS2X_INPUT_SCRIPT_VSYNC = '1'; PS2X_INPUT_SCRIPT = '20:start:150,26:cross:150,31:cross:150' } }
}

# Build the request env. Presets always exit on vsync and carry a wall-clock safety net.
$req = [ordered]@{}
if ($Native) {
    # The native exe has no vsync exit; it runs PS2X_EXIT_AFTER_FRAMES frames (default 992). Whole run is measured.
    $req['PS2X_RUN_NATIVE'] = '1'
    $req['PS2X_EXIT_AFTER_FRAMES'] = '992'
    $from = 0; $to = [int64]::MaxValue
    if ($Seconds -gt 0) { $req['PS2X_EXIT_AFTER_SECONDS'] = [string]$Seconds }
} elseif ($Scene -eq 'custom') {
    if ($Seconds -le 0 -and -not $Env.ContainsKey('PS2X_EXIT_AFTER_VSYNC')) { throw 'custom needs -Seconds or PS2X_EXIT_AFTER_VSYNC in -Env' }
    $from = 0; $to = [int64]::MaxValue
    if ($Seconds -gt 0) { $req['PS2X_EXIT_AFTER_SECONDS'] = [string]$Seconds }
} else {
    $pr = $presets[$Scene]
    $from = $pr.from; $to = $pr.to
    foreach ($k in $pr.env.Keys) { $req[$k] = $pr.env[$k] }
    $req['PS2X_EXIT_AFTER_VSYNC'] = [string]$pr.exit
    $req['PS2X_EXIT_AFTER_SECONDS'] = [string]($(if ($Seconds -gt 0) { $Seconds } else { 300 }))
}
foreach ($k in $Env.Keys) { $req[$k] = [string]$Env[$k] }
$rand = '{0:x4}' -f (Get-Random -Maximum 65535)
$cleanLabel = ($(if ($Label) { $Label } else { $Scene }) -replace '[^A-Za-z0-9_-]', '_')
$id = '{0}-{1}-{2}' -f (Get-Date -Format 'yyyyMMdd-HHmmss'), $cleanLabel, $rand
$cores = [Environment]::ProcessorCount

function Read-Text([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return '' }
    try {
        $fs = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
        $sr = New-Object IO.StreamReader($fs)
        $t = $sr.ReadToEnd(); $sr.Close(); return $t
    } catch { return '' }
}

function Get-Field([string]$text, [string]$key) {
    if ($text -match "(?m)^$key=(.*?)\r?$") { return $Matches[1].Trim() }
    return $null
}

# Write a request on the share and wait for its done.txt. Returns id, folder and done text.
function Submit-Remote([System.Collections.IDictionary]$r, [string]$tag, [int]$waitSec) {
    $remote = Join-Path $Share 'remote'
    if (-not (Test-Path -LiteralPath $remote)) { throw "remote folder not found: $remote (is the share mounted and haswell_watch deployed?)" }
    $rid = '{0}-{1}-{2}' -f (Get-Date -Format 'yyyyMMdd-HHmmss'), $tag, ('{0:x4}' -f (Get-Random -Maximum 65535))
    $lines = @(); foreach ($k in $r.Keys) { $lines += "$k=$($r[$k])" }
    $part = Join-Path $remote "tmp-$rid.part"
    [IO.File]::WriteAllText($part, (($lines -join "`r`n") + "`r`n"), [Text.Encoding]::ASCII)
    $reqPath = Join-Path $remote "req-$rid.txt"
    Rename-Item -LiteralPath $part -NewName (Split-Path -Leaf $reqPath)
    # The watcher renames the request to .running when it takes it.
    $picked = $false
    $deadline = (Get-Date).AddSeconds(15)
    while ((Get-Date) -lt $deadline) {
        if (-not (Test-Path -LiteralPath $reqPath)) { $picked = $true; break }
        Start-Sleep -Milliseconds 500
    }
    if (-not $picked) {
        Remove-Item -LiteralPath $reqPath -ErrorAction SilentlyContinue
        throw "watcher not running (request $rid not picked up within 15 s; start run_watch.bat on the test PC, or it is busy)"
    }
    $dir = Join-Path $remote $rid
    $doneFile = Join-Path $dir 'done.txt'
    $deadline = (Get-Date).AddSeconds($waitSec)
    while (-not (Test-Path -LiteralPath $doneFile)) {
        if ((Get-Date) -gt $deadline) { throw "timed out after $waitSec s waiting for $doneFile" }
        Start-Sleep -Seconds 2
    }
    return [pscustomobject]@{ Id = $rid; Dir = $dir; Done = (Read-Text $doneFile) }
}

$cpuSec = $null; $wallSec = $null; $runner = 'recomp'
if ($Local) {
    $exe = Join-Path $LocalDir 'ps2EntryRunner.exe'
    if (@(Get-Process -Name ps2EntryRunner -ErrorAction SilentlyContinue).Count -gt 0) { throw 'ps2EntryRunner already running; refusing to start' }
    $dir = Join-Path $scratch "remote-local\$id"
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $r = @(); foreach ($k in $req.Keys) { $r += "$k=$($req[$k])" }
    [IO.File]::WriteAllText((Join-Path $dir 'request.txt'), (($r -join "`r`n") + "`r`n"))
    $applied = @{ PS2X_GS_BACKEND = 'gl'; PS2X_FPS_LOG = '1' }
    foreach ($k in $req.Keys) { $applied[$k] = $req[$k] }
    if (-not $applied.ContainsKey('PS2X_GS_BACKEND')) { $applied['PS2X_GS_BACKEND'] = 'gl' }
    $timeout = if ($req.Contains('PS2X_EXIT_AFTER_SECONDS')) { [int]$req['PS2X_EXIT_AFTER_SECONDS'] + 60 } else { 180 }
    $runLog = Join-Path $dir 'run.log'; $errLog = Join-Path $dir 'run_err.log'
    foreach ($k in $applied.Keys) { [Environment]::SetEnvironmentVariable($k, [string]$applied[$k]) }
    $sw = [Diagnostics.Stopwatch]::StartNew()
    try {
        $p = Start-Process -FilePath $exe -ArgumentList ('"' + $Elf + '"') -WorkingDirectory $LocalDir `
            -RedirectStandardOutput $runLog -RedirectStandardError $errLog -WindowStyle Hidden -PassThru
    } finally {
        foreach ($k in $applied.Keys) { [Environment]::SetEnvironmentVariable($k, $null) }
    }
    $null = $p.Handle  # cache the handle so ExitCode is kept for redirected processes
    if ($AffinityMask -gt 0) { $p.ProcessorAffinity = [IntPtr]$AffinityMask }
    $killed = $false
    if (-not $p.WaitForExit($timeout * 1000)) {
        & taskkill.exe /PID $p.Id /T /F | Out-Null; $p.WaitForExit(10000) | Out-Null; $killed = $true
    }
    $sw.Stop(); $wallSec = $sw.Elapsed.TotalSeconds
    $cpuSec = $p.TotalProcessorTime.TotalSeconds
    $exitCode = if ($killed) { -1 } else { $p.ExitCode }
    $machine = 'local'
} else {
    if ($Native) {
        $runner = 'native'
        # 1. Locate and (if newer) copy the native exe to the share.
        $src = if ($NativeExe) { $NativeExe } else { [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\build\native\Release\kaido_native.exe')) }
        if (-not (Test-Path -LiteralPath $src)) { throw "native exe not found: $src (build it with scripts\build_native.ps1)" }
        $dst = Join-Path $Share 'kaido_native.exe'
        if (-not (Test-Path -LiteralPath $dst) -or (Get-Item -LiteralPath $src).LastWriteTime -gt (Get-Item -LiteralPath $dst).LastWriteTime) {
            Copy-Item -LiteralPath $src -Destination $dst -Force
            Write-Output "copied $src -> $dst"
        }
        # 2. Probe the watcher version (old watchers ignore PS2X_PROBE and run the game for 1 s).
        $probe = Submit-Remote ([ordered]@{ PS2X_PROBE = '1'; PS2X_EXIT_AFTER_SECONDS = '1' }) 'probe' 90
        $ver = Get-Field $probe.Done 'WATCHER_VERSION'
        if (-not $ver -or [int]$ver -lt 2) {
            throw "watcher on the test PC is too old for -Native (no WATCHER_VERSION >= 2 in done.txt). Restart run_watch.bat there, then retry."
        }
        Write-Output "watcher version $ver"
    }
    $sub = Submit-Remote $req $(if ($Native) { 'native' } else { $Scene }) $TimeoutSec
    $id = $sub.Id; $dir = $sub.Dir; $done = $sub.Done
    $exitCode = if ($done -match '(?m)^exit=(-?\d+)') { [int]$Matches[1] } else { -99 }
    $cpuSec = Get-Field $done 'cpu_sec'; $wallSec = Get-Field $done 'wall_sec'
    if ($cpuSec -eq 'n/a') { $cpuSec = $null }
    $cpuSec = if ($cpuSec) { [double]$cpuSec } else { $null }
    $wallSec = if ($wallSec) { [double]$wallSec } else { $null }
    $machine = 'haswell'
    $runLog = Join-Path $dir 'run.log'; $errLog = Join-Path $dir 'run_err.log'
}

# FPS summary. Recomp: per-second [FPS] lines in stderr over the measure window (guest vsync ticks).
# Native: the exe's own "summary:" line on stdout (the whole run).
$fps = New-Object System.Collections.ArrayList
$errText = Read-Text $errLog
$logText = Read-Text $runLog
if ($runner -eq 'native') {
    $gameAvg = 'n/a'; $hostAvg = 'n/a'; $shown = 'n/a'; $dup = 'n/a'; $skip = 'n/a'; $pdrop = 'n/a'
    $m = [regex]::Match($logText, 'summary: (\d+) frames, \d+ ticks in ([\d.]+) s \(avg fps=([\d.]+)')
    if ($m.Success) { $gameAvg = $m.Groups[3].Value; $winText = "native $($m.Groups[1].Value) frames in $($m.Groups[2].Value) s" }
    else { $winText = 'native (no summary line)' }
    $fpsN = 0
} else {
    foreach ($m in [regex]::Matches($errText, '\[FPS\] t=([\d.]+) game=([\d.]+) host=([\d.]+) vsync=(\d+)(?: shown=(\d+) dup=(\d+) skip=(\d+)(?: pdrop=(\d+))?)?')) {
        $v = [int64]$m.Groups[4].Value
        if ($v -lt $from -or $v -gt $to) { continue }
        [void]$fps.Add([pscustomobject]@{
            game = [double]$m.Groups[2].Value; host = [double]$m.Groups[3].Value
            shown = [double]("0" + $m.Groups[5].Value); dup = [double]("0" + $m.Groups[6].Value)
            skip = [double]("0" + $m.Groups[7].Value); pdrop = [double]("0" + $m.Groups[8].Value) })
    }
    function Avg($xs, $name) { if ($xs.Count -eq 0) { return 'n/a' }; ('{0:N2}' -f (($xs | Measure-Object -Property $name -Average).Average)) }
    $gameAvg = Avg $fps 'game'; $hostAvg = Avg $fps 'host'; $shown = Avg $fps 'shown'
    $dup = Avg $fps 'dup'; $skip = Avg $fps 'skip'; $pdrop = Avg $fps 'pdrop'
    $winText = if ($to -eq [int64]::MaxValue) { 'all' } else { "v$from-$to" }
    $fpsN = $fps.Count
}
$warn = @()
foreach ($t in @($errText, $logText)) {
    $warn += @($t -split "`r?`n" | Where-Object { $_ -match '(?i)\[GS-GL\].*WARNING|\berror\b' })
}

# CPU: % of one core and of the whole machine.
if ($null -ne $cpuSec -and $null -ne $wallSec -and $wallSec -gt 0) {
    $cpuCore = '{0:N1}' -f (100 * $cpuSec / $wallSec)
    $cpuMach = '{0:N1}' -f (100 * $cpuSec / ($wallSec * $cores))
    $cpuText = "cpu $cpuCore% core / $cpuMach% machine (cpu {0:N2} s, wall {1:N2} s, {2} cores)" -f $cpuSec, $wallSec, $cores
} else {
    $cpuCore = 'n/a'; $cpuMach = 'n/a'; $cpuText = 'cpu n/a'
}

$summary = '{0} | {1} | {2} | exit={3} | game {4} | host {5} | shown {6} dup {7} skip {8} pdrop {9} per s | window {10} n={11} | {12}' -f `
    $id, $machine, $runner, $exitCode, $gameAvg, $hostAvg, $shown, $dup, $skip, $pdrop, $winText, $fpsN, $cpuText
if ($Local -and $killed) { $summary += ' | KILLED (timeout)' }
Write-Output $summary
Write-Output "logs: $dir"
if ($warn.Count -gt 0) {
    Write-Output ("[GS-GL]/error lines: {0}" -f $warn.Count)
    $warn | Select-Object -First 10 | ForEach-Object { Write-Output ("  " + $_) }
}
if (-not (Test-Path -LiteralPath $tsv)) {
    Set-Content -LiteralPath $tsv -Value "time`tid`tmachine`trunner`tscene`texit`tgame`thost`tshown`tdup`tskip`tpdrop`twindow`tn`twarnings`tcpu_sec`twall_sec`tcpu_pct_core`tcpu_pct_machine" -Encoding utf8
}
$cpuSecOut = if ($null -ne $cpuSec) { '{0:N3}' -f $cpuSec } else { 'n/a' }
$wallSecOut = if ($null -ne $wallSec) { '{0:N3}' -f $wallSec } else { 'n/a' }
Add-Content -LiteralPath $tsv -Value ("{0}`t{1}`t{2}`t{3}`t{4}`t{5}`t{6}`t{7}`t{8}`t{9}`t{10}`t{11}`t{12}`t{13}`t{14}`t{15}`t{16}`t{17}" -f `
    (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $id, $machine, $runner, $Scene, $exitCode, $gameAvg, $hostAvg, $shown, $dup, $skip, $pdrop, $winText, $fpsN, $warn.Count, `
    $cpuSecOut, $wallSecOut, $cpuCore, $cpuMach) -Encoding utf8
