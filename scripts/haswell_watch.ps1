# haswell_watch.ps1 - remote test watcher. Runs on the test PC from the share folder (kaido3-test\).
# The parent writes a request file remote\req-<id>.txt (KEY=VALUE lines, written under a temp name and
# renamed into place). This script takes the oldest request, runs one game process, and writes
# remote\<id>\done.txt. Start it with run_watch.bat and leave the window open.
#
# Request rules:
#   - Only keys matching ^PS2X_[A-Z0-9_]+$ are applied; every other line is logged and ignored.
#   - Recomp (default): runs ps2EntryRunner.exe with the game ELF.
#       PS2X_GS_BACKEND defaults to gl and PS2X_FPS_LOG to 1 (a request may override PS2X_GS_BACKEND).
#       PS2X_EXIT_AFTER_VSYNC or PS2X_EXIT_AFTER_SECONDS is required; if neither is given,
#       PS2X_EXIT_AFTER_SECONDS=120 is used. Hard timeout: EXIT_AFTER_SECONDS + 60 s, or 180 s.
#   - Native: PS2X_RUN_NATIVE=1 runs kaido_native.exe from this folder instead:
#       kaido_native.exe --game <root>\game --frames N --stats
#       N = PS2X_EXIT_AFTER_FRAMES (default 992). Stdout goes to run.log. Hard timeout:
#       PS2X_EXIT_AFTER_SECONDS + 60 s if given, else 120 s. Other PS2X_ keys are not passed to it.
#   - PS2X_PROBE=1 writes done.txt at once without running anything (used by haswell_run.ps1 -Native
#     to check the watcher version; old watchers ignore it and run the game, so send EXIT_AFTER_SECONDS=1).
#   - done.txt contains WATCHER_VERSION (this file's version), exit, killed, note, timing and CPU:
#     cpu_sec = user+kernel CPU time of the game process (all its threads, not children),
#     wall_sec = Start-Process to exit (includes process startup), cpu_pct_core = 100*cpu/wall,
#     cpu_pct_machine = cpu_pct_core / cores.
$ErrorActionPreference = 'Stop'
$WATCHER_VERSION = 2
$root   = $PSScriptRoot
$remote = Join-Path $root 'remote'
$exe    = Join-Path $root 'ps2EntryRunner.exe'
$nativeExe = Join-Path $root 'kaido_native.exe'
$gameDir   = Join-Path $root 'game'
$elf    = 'game\SLPM_660.22'
New-Item -ItemType Directory -Force -Path $remote | Out-Null

function Write-Log([string]$msg) { Write-Host ('{0} {1}' -f (Get-Date -Format 'HH:mm:ss'), $msg) }

# CPU lines for done.txt. $p is the cached Process (its TotalProcessorTime stays readable after exit).
function Get-CpuLines($p, [double]$wallSec) {
    $cores = [Environment]::ProcessorCount
    $out = New-Object System.Collections.ArrayList
    try {
        $cpu = $p.TotalProcessorTime.TotalSeconds
        [void]$out.Add(('cpu_sec={0:N3}' -f $cpu))
        [void]$out.Add(('wall_sec={0:N3}' -f $wallSec))
        if ($wallSec -gt 0) {
            [void]$out.Add(('cpu_pct_core={0:N1}' -f (100 * $cpu / $wallSec)))
            [void]$out.Add(('cpu_pct_machine={0:N1}' -f (100 * $cpu / ($wallSec * $cores))))
        }
    } catch {
        [void]$out.Add('cpu_sec=n/a')
    }
    [void]$out.Add("cores=$cores")
    return $out
}

function Invoke-Job([System.IO.FileInfo]$req) {
    # Claim the request: rename to .running (fails if another watcher already took it).
    $id = $req.BaseName -replace '^req-', ''
    $running = Join-Path $remote ("req-$id.running")
    Rename-Item -LiteralPath $req.FullName -NewName (Split-Path -Leaf $running) -ErrorAction Stop
    $dir = Join-Path $remote $id
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $start = Get-Date
    $applied = [ordered]@{}
    $ignored = New-Object System.Collections.ArrayList
    $lines = Get-Content -LiteralPath $running -Encoding UTF8
    foreach ($line in $lines) {
        $t = $line.Trim()
        if ($t -eq '' -or $t.StartsWith('#')) { continue }
        $i = $t.IndexOf('=')
        if ($i -lt 1) { [void]$ignored.Add($t); continue }
        $k = $t.Substring(0, $i).Trim()
        $v = $t.Substring($i + 1)
        if ($k -cmatch '^PS2X_[A-Z0-9_]+$') { $applied[$k] = $v } else { [void]$ignored.Add($k) }
    }
    $probe  = ($applied.Contains('PS2X_PROBE') -and $applied['PS2X_PROBE'] -eq '1')
    $native = ($applied.Contains('PS2X_RUN_NATIVE') -and $applied['PS2X_RUN_NATIVE'] -eq '1')
    $applied.Remove('PS2X_PROBE'); $applied.Remove('PS2X_RUN_NATIVE')

    if ($probe) {
        $body = New-Object System.Collections.ArrayList
        [void]$body.Add("WATCHER_VERSION=$WATCHER_VERSION")
        [void]$body.Add('exit=0'); [void]$body.Add('killed=0'); [void]$body.Add('note=probe (nothing run)')
        [void]$body.Add('runner=none')
        [IO.File]::WriteAllText((Join-Path $dir 'done.txt'), (($body -join "`r`n") + "`r`n"), [Text.Encoding]::ASCII)
        Remove-Item -LiteralPath $running -Force
        Write-Log ("job {0}: probe, watcher version {1}" -f $id, $WATCHER_VERSION)
        return
    }

    Copy-Item -LiteralPath $running -Destination (Join-Path $dir 'request.txt') -Force
    $runner = if ($native) { 'native' } else { 'recomp' }
    $cmdLines = New-Object System.Collections.ArrayList   # lines that describe what was run

    # $envSet = PS2X_ variables put into the game process environment (none for native).
    if ($native) {
        $frames = 992
        if ($applied.Contains('PS2X_EXIT_AFTER_FRAMES')) { $frames = [int]$applied['PS2X_EXIT_AFTER_FRAMES'] }
        $timeout = if ($applied.Contains('PS2X_EXIT_AFTER_SECONDS')) { [int]$applied['PS2X_EXIT_AFTER_SECONDS'] + 60 } else { 120 }
        $envSet = @{}
        $exeUsed = $nativeExe
        $argLine = "--game `"$gameDir`" --frames $frames --stats"
        [void]$cmdLines.Add("native_args=$argLine")
    } else {
        if (-not $applied.Contains('PS2X_GS_BACKEND')) { $applied['PS2X_GS_BACKEND'] = 'gl' }
        $applied['PS2X_FPS_LOG'] = '1'
        $hasVsync = $applied.Contains('PS2X_EXIT_AFTER_VSYNC')
        if (-not $hasVsync -and -not $applied.Contains('PS2X_EXIT_AFTER_SECONDS')) {
            $applied['PS2X_EXIT_AFTER_SECONDS'] = '120'
        }
        if ($applied.Contains('PS2X_EXIT_AFTER_SECONDS')) {
            $timeout = [int]$applied['PS2X_EXIT_AFTER_SECONDS'] + 60
        } else { $timeout = 180 }
        $envSet = $applied
        $exeUsed = $exe
        $argLine = '"' + $elf + '"'
    }

    $killed = 0; $p = $null; $wallSec = 0.0
    # Only one game process at a time: refuse if one is already alive (do not touch it).
    if (@(Get-Process -Name ps2EntryRunner, kaido_native -ErrorAction SilentlyContinue).Count -gt 0) {
        $exitCode = -2; $note = 'another game process is running'
    } elseif (-not (Test-Path -LiteralPath $exeUsed)) {
        $exitCode = -3; $note = "$(Split-Path -Leaf $exeUsed) not found"
    } else {
        # Clear PS2X_* in this process so nothing leaks between jobs, then set the request's env.
        foreach ($n in @(Get-ChildItem Env: | Where-Object { $_.Name -like 'PS2X_*' } | ForEach-Object { $_.Name })) {
            Remove-Item -LiteralPath "Env:$n" -ErrorAction SilentlyContinue
        }
        foreach ($k in $envSet.Keys) { [Environment]::SetEnvironmentVariable($k, [string]$envSet[$k]) }
        $runLog = Join-Path $dir 'run.log'
        $errLog = Join-Path $dir 'run_err.log'
        $sw = [Diagnostics.Stopwatch]::StartNew()
        try {
            $p = Start-Process -FilePath $exeUsed -ArgumentList $argLine -WorkingDirectory $root `
                -RedirectStandardOutput $runLog -RedirectStandardError $errLog -WindowStyle Hidden -PassThru
        } finally {
            foreach ($k in $envSet.Keys) { Remove-Item -LiteralPath "Env:$k" -ErrorAction SilentlyContinue }
        }
        $null = $p.Handle  # cache the handle so ExitCode is kept for redirected processes
        if (-not $p.WaitForExit($timeout * 1000)) {
            & taskkill.exe /PID $p.Id /T /F | Out-Null
            $p.WaitForExit(10000) | Out-Null
            $killed = 1
        }
        $sw.Stop(); $wallSec = $sw.Elapsed.TotalSeconds
        $exitCode = if ($killed) { -1 } else { $p.ExitCode }
        $note = if ($killed) { "killed after $timeout s (hard timeout)" } else { 'exited' }
    }
    $end = Get-Date
    $buildInfo = Join-Path $root 'BUILD_INFO.txt'
    $bi = if (Test-Path -LiteralPath $buildInfo) { Get-Content -LiteralPath $buildInfo -Raw } else { "(no BUILD_INFO.txt)`r`n" }
    $body = New-Object System.Collections.ArrayList
    [void]$body.Add("WATCHER_VERSION=$WATCHER_VERSION")
    [void]$body.Add("runner=$runner")
    [void]$body.Add("exit=$exitCode")
    [void]$body.Add("killed=$killed")
    [void]$body.Add("note=$note")
    [void]$body.Add("timeout_sec=$timeout")
    [void]$body.Add("start=" + $start.ToString('yyyy-MM-dd HH:mm:ss'))
    [void]$body.Add("end=" + $end.ToString('yyyy-MM-dd HH:mm:ss'))
    if ($p -ne $null) { foreach ($l in (Get-CpuLines $p $wallSec)) { [void]$body.Add($l) } }
    foreach ($l in $cmdLines) { [void]$body.Add($l) }
    foreach ($k in $applied.Keys) { [void]$body.Add("env $k=$($applied[$k])") }
    foreach ($n in $ignored) { [void]$body.Add("ignored $n") }
    if ($p -ne $null) { $p.Dispose() }
    [void]$body.Add('--- BUILD_INFO ---')
    $done = ($body -join "`r`n") + "`r`n" + $bi.TrimEnd() + "`r`n"
    # done.txt is written last, so a reader that sees it also sees complete logs.
    [IO.File]::WriteAllText((Join-Path $dir 'done.txt'), $done, [Text.Encoding]::ASCII)
    Remove-Item -LiteralPath $running -Force
    Write-Log ("job {0} ({1}): exit={2} killed={3} {4} ignored={5}" -f $id, $runner, $exitCode, $killed, $note, $ignored.Count)
}

Write-Log "watching $remote (watcher version $WATCHER_VERSION; Ctrl+C or close the window to stop)"
while ($true) {
    try {
        $reqs = @(Get-ChildItem -LiteralPath $remote -Filter 'req-*.txt' -File -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime, Name)
        if ($reqs.Count -gt 0) { Invoke-Job $reqs[0] }
    } catch {
        Write-Log ("job error: " + $_.Exception.Message)
    }
    Start-Sleep -Seconds 3
}
