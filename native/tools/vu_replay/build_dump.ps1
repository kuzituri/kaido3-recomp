# Builds build/vu_replay/vu_usage_dump.exe (interpreter decode dump used by vu1_translate.py --verify-usage).
$repo = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$out  = Join-Path $repo 'build\vu_replay'
New-Item -ItemType Directory -Force -Path $out | Out-Null
$vu   = Join-Path $repo 'PS2Recomp\ps2xRuntime\src\lib\vu'
$inc  = Join-Path $repo 'PS2Recomp\ps2xRuntime\include'
$vc   = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
$cmd  = "`"$vc`" >nul && cl /nologo /std:c++20 /O2 /Ob2 /Oi /fp:precise /arch:AVX2 /GS- /EHsc /DNDEBUG " +
        "/I `"$PSScriptRoot\stubs`" /I `"$inc`" /I `"$vu`" `"$PSScriptRoot\vu_usage_dump.cpp`" /Fe`"$out\vu_usage_dump.exe`" /Fo`"$out\vu_usage_dump.obj`""
cmd /c $cmd
exit $LASTEXITCODE
