# Configure (first run only) and build the ps2EntryRunner target in Release.
# Source: <repo>/PS2Recomp   Build dir: <repo>/build   Log: <repo>/build/build_release.log
$repo  = Split-Path -Parent $PSScriptRoot
$src   = Join-Path $repo 'PS2Recomp'
$build = Join-Path $repo 'build'
$cmake = 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$log   = Join-Path $build 'build_release.log'
New-Item -ItemType Directory -Force -Path $build | Out-Null
if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
    & $cmake -S $src -B $build -G 'Visual Studio 18 2026' -A x64 > $log 2>&1
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& $cmake --build $build --config Release --target ps2EntryRunner -- /m >> $log 2>&1
exit $LASTEXITCODE
