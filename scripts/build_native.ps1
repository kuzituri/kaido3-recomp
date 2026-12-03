# Configures (first run only) and builds the native port (native\) in Release.
# Build dir: <repo>\build\native (separate from the PS2Recomp build in <repo>\build).
# Log: <repo>\build\native\build_native.log. Exit code is the build's exit code.
# Output: build\native\Release\kaido_native.exe
$repo  = Split-Path -Parent $PSScriptRoot
$src   = Join-Path $repo 'native'
$build = Join-Path $repo 'build\native'
$cmake = 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$log   = Join-Path $build 'build_native.log'
New-Item -ItemType Directory -Force -Path $build | Out-Null
if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
    & $cmake -S $src -B $build -G 'Visual Studio 18 2026' -A x64 > $log 2>&1
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& $cmake --build $build --config Release --target kaido_native -- /m >> $log 2>&1
exit $LASTEXITCODE
