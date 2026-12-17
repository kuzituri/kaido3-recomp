# Builds build/vu_replay/vu_replay.exe from the oracle's VU1 interpreter sources (same flags as ReleaseMode.cmake).
$repo = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$out  = Join-Path $repo 'build\vu_replay'
New-Item -ItemType Directory -Force -Path $out | Out-Null
$vu   = Join-Path $repo 'PS2Recomp\ps2xRuntime\src\lib\vu'
$inc  = Join-Path $repo 'PS2Recomp\ps2xRuntime\include'
$vc   = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
$cmd  = "`"$vc`" >nul && cl /nologo /std:c++20 /O2 /Ob2 /Oi /fp:precise /arch:AVX2 /GS- /EHsc /DNDEBUG " +
        "/I `"$PSScriptRoot\stubs`" /I `"$inc`" /I `"$vu`" `"$PSScriptRoot\vu_replay.cpp`" /Fe`"$out\vu_replay.exe`" /Fo`"$out\\`""
cmd /c $cmd
exit $LASTEXITCODE
