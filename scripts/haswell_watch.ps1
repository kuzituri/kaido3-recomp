# haswell_watch.ps1 - remote test watcher. Runs on the test PC from the share folder (kaido3-test\).
# The parent writes a request file remote\req-<id>.txt (KEY=VALUE lines, written under a temp name and
# renamed into place). This script takes the oldest request, runs ps2EntryRunner.exe once, and writes
# remote\<id>\done.txt. Start it with run_watch.bat and leave the window open.
#
# Request rules:
#   - Only keys matching ^PS2X_[A-Z0-9_]+$ are applied; every other line is logged and ignored.
#   - PS2X_GS_BACKEND defaults to gl and PS2X_FPS_LOG to 1 (a request may override PS2X_GS_BACKEND).
#   - PS2X_EXIT_AFTER_VSYNC or PS2X_EXIT_AFTER_SECONDS is required; if neither is given,
#     PS2X_EXIT_AFTER_SECONDS=120 is used.
#   - Hard timeout: EXIT_AFTER_SECONDS + 60 s, or 180 s when only EXIT_AFTER_VSYNC is given.
$ErrorActionPreference = 'Stop'
$root   = $PSScriptRoot
$remote = Join-Path $root 'remote'
$exe    = Join-Path $root 'ps2EntryRunner.exe'
$elf    = 'game\SLPM_660.22'
New-Item -ItemType Directory -Force -Path $remote | Out-Null

function Write-Log([string]$msg) { Write-Host ('{0} {1}' -f (Get-Date -Format 'HH:mm:ss'), $msg) }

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
    if (-not $applied.Contains('PS2X_GS_BACKEND')) { $applied['PS2X_GS_BACKEND'] = 'gl' }
    $applied['PS2X_FPS_LOG'] = '1'
    $hasVsync = $applied.Contains('PS2X_EXIT_AFTER_VSYNC')
    if (-not $hasVsync -and -not $applied.Contains('PS2X_EXIT_AFTER_SECONDS')) {
        $applied['PS2X_EXIT_AFTER_SECONDS'] = '120'
    }
    if ($applied.Contains('PS2X_EXIT_AFTER_SECONDS')) {
        $timeout = [int]$applied['PS2X_EXIT_AFTER_SECONDS'] + 60
    } else { $timeout = 180 }
    Copy-Item -LiteralPath $running -Destination (Join-Path $dir 'request.txt') -Force

    # Only one game process at a time: refuse if one is already alive (do not touch it).
    if (@(Get-Process -Name ps2EntryRunner -ErrorAction SilentlyContinue).Count -gt 0) {
        $exitCode = -2; $killed = 0; $note = 'another ps2EntryRunner is running'
    } elseif (-not (Test-Path -LiteralPath $exe)) {
        $exitCode = -3; $killed = 0; $note = 'ps2EntryRunner.exe not found'
    } else {
        # Clear PS2X_* in this process so nothing leaks between jobs, then set the request's env.
        foreach ($n in @(Get-ChildItem Env: | Where-Object { $_.Name -like 'PS2X_*' } | ForEach-Object { $_.Name })) {
            Remove-Item -LiteralPath "Env:$n" -ErrorAction SilentlyContinue
        }
        foreach ($k in $applied.Keys) { [Environment]::SetEnvironmentVariable($k, [string]$applied[$k]) }
        $runLog = Join-Path $dir 'run.log'
        $errLog = Join-Path $dir 'run_err.log'
        $p = $null
        try {
            $p = Start-Process -FilePath $exe -ArgumentList ('"' + $elf + '"') -WorkingDirectory $root `
                -RedirectStandardOutput $runLog -RedirectStandardError $errLog -WindowStyle Hidden -PassThru
        } finally {
            foreach ($k in $applied.Keys) { Remove-Item -LiteralPath "Env:$k" -ErrorAction SilentlyContinue }
        }
        $null = $p.Handle  # cache the handle so ExitCode is kept for redirected processes
        $killed = 0
        if (-not $p.WaitForExit($timeout * 1000)) {
            & taskkill.exe /PID $p.Id /T /F | Out-Null
            $p.WaitForExit(10000) | Out-Null
            $killed = 1
        }
        $exitCode = if ($killed) { -1 } else { $p.ExitCode }
        $note = if ($killed) { "killed after $timeout s (hard timeout)" } else { 'exited' }
        $p.Dispose()
    }
    $end = Get-Date
    $buildInfo = Join-Path $root 'BUILD_INFO.txt'
    $bi = if (Test-Path -LiteralPath $buildInfo) { Get-Content -LiteralPath $buildInfo -Raw } else { "(no BUILD_INFO.txt)`r`n" }
    $body = New-Object System.Collections.ArrayList
    [void]$body.Add("exit=$exitCode")
    [void]$body.Add("killed=$killed")
    [void]$body.Add("note=$note")
    [void]$body.Add("timeout_sec=$timeout")
    [void]$body.Add("start=" + $start.ToString('yyyy-MM-dd HH:mm:ss'))
    [void]$body.Add("end=" + $end.ToString('yyyy-MM-dd HH:mm:ss'))
    foreach ($k in $applied.Keys) { [void]$body.Add("env $k=$($applied[$k])") }
    foreach ($n in $ignored) { [void]$body.Add("ignored $n") }
    [void]$body.Add('--- BUILD_INFO ---')
    $done = ($body -join "`r`n") + "`r`n" + $bi.TrimEnd() + "`r`n"
    # done.txt is written last, so a reader that sees it also sees complete logs.
    [IO.File]::WriteAllText((Join-Path $dir 'done.txt'), $done, [Text.Encoding]::ASCII)
    Remove-Item -LiteralPath $running -Force
    Write-Log ("job {0}: exit={1} killed={2} {3} ignored={4}" -f $id, $exitCode, $killed, $note, $ignored.Count)
}

Write-Log "watching $remote (Ctrl+C or close the window to stop)"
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
