# Builds the native port into <repo>\build\native_net, for work next to another build of build\native (native/docs/netplay.md).
# Uses the sources that build\native has fetched already. Log: build\native_net\build_native.log.
$repo  = Split-Path -Parent $PSScriptRoot
$src   = Join-Path $repo 'native'
$build = Join-Path $repo 'build\native_net'
$deps  = Join-Path $repo 'build\native\_deps'
$cmake = 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$log   = Join-Path $build 'build_native.log'
New-Item -ItemType Directory -Force -Path $build | Out-Null
if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
    & $cmake -S $src -B $build -G 'Visual Studio 18 2026' -A x64 "-DFETCHCONTENT_SOURCE_DIR_SDL3=$deps\sdl3-src" "-DFETCHCONTENT_SOURCE_DIR_NVRHI=$deps\nvrhi-src" "-DFETCHCONTENT_SOURCE_DIR_VULKAN_HEADERS=$deps\vulkan_headers-src" "-DFETCHCONTENT_SOURCE_DIR_DIRECTX_HEADERS=$deps\directx_headers-src" > $log 2>&1
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& $cmake --build $build --config Release --target kaido_native -- /m > $log 2>&1
exit $LASTEXITCODE
