@echo off
rem Launch KAIDO (SLPM_660.22) with the recompiled runner. Works on Windows 10 and 11.
rem Usage: run.bat [path\to\SLPM_660.22] [cpu|gl]
rem   - ELF default: game\SLPM_660.22 next to this file
rem   - Renderer default: gl (OpenGL 4.3). Use cpu if the GPU/driver lacks OpenGL 4.3.
rem Output goes to run.log / run_err.log in the runner folder.
setlocal
set "ROOT=%~dp0"

set "EXE=%ROOT%ps2EntryRunner.exe"
if not exist "%EXE%" set "EXE=%ROOT%build\ps2xRuntime\Release\ps2EntryRunner.exe"
if not exist "%EXE%" (
    echo ps2EntryRunner.exe not found. Build it first: powershell -NoProfile -File scripts\build_release.ps1
    pause
    exit /b 1
)

set "ELF=%~1"
if "%ELF%"=="" set "ELF=%ROOT%game\SLPM_660.22"
if not exist "%ELF%" (
    echo Game ELF not found: %ELF%
    echo Put your own copy of the game files in the game folder, or pass the path as the first argument.
    pause
    exit /b 1
)
for %%I in ("%ELF%") do set "ELF=%%~fI"

if not "%~2"=="" (
    set "PS2X_GS_BACKEND=%~2"
) else if not defined PS2X_GS_BACKEND (
    set "PS2X_GS_BACKEND=gl"
)

for %%I in ("%EXE%") do set "RUNDIR=%%~dpI"
pushd "%RUNDIR%"
"%EXE%" "%ELF%" > run.log 2> run_err.log
set "RC=%ERRORLEVEL%"
popd

if not "%RC%"=="0" (
    echo The runner exited with code %RC%. See "%RUNDIR%run_err.log".
    pause
)
exit /b %RC%
