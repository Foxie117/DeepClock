@echo off
setlocal
cd /d "%~dp0"
if not exist build mkdir build
if /I "%VSCMD_ARG_TGT_ARCH%"=="x64" goto compile
set "FINDER=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%I in (`"%FINDER%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 1
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 exit /b 1
:compile
set "FLAGS=/nologo /std:c++20 /utf-8 /permissive- /EHsc /O2 /MT /W4 /WX /DNOMINMAX /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /Isrc /Fo:build\"
set "LIBS=user32.lib gdi32.lib advapi32.lib shell32.lib cfgmgr32.lib hid.lib dwmapi.lib comctl32.lib ole32.lib uuid.lib"
set "OUTPUT=DeepClock.exe"
set "EXTRA="
if /I "%1"=="probe" goto probe
rc /nologo /fo build\clock.res src\clock.rc || exit /b 1
if /I "%1"=="test" goto test
if /I "%1"=="tray-test" (
    set "OUTPUT=build\DeepClockCheck.exe"
    set "EXTRA=/DDEEPCLOCK_TRAY_TEST"
) else if not "%1"=="" (
    echo Usage: build.cmd [test^|probe^|tray-test]
    exit /b 2
)
set "CORE=src\worker.cpp src\device.cpp src\cpu.cpp src\diagnostics.cpp"
cl %FLAGS% %EXTRA% /Fe:%OUTPUT% src\main.cpp src\helper.cpp src\ui.cpp src\conflicts.cpp src\publisher.cpp %CORE% build\clock.res %LIBS% wintrust.lib crypt32.lib /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTINPUT:src\clock.manifest /OPT:REF /OPT:ICF /Brepro || exit /b 1
if /I "%1"=="tray-test" exit /b 0
rc /nologo /d DEEPCLOCK_CLI /fo build\cli.res src\clock.rc || exit /b 1
cl %FLAGS% /Fe:DeepClockCLI.exe src\cli.cpp src\cli_windows.cpp build\worker.obj build\device.obj build\cpu.obj build\diagnostics.obj build\cli.res %LIBS% /link /SUBSYSTEM:CONSOLE /OPT:REF /OPT:ICF /Brepro
exit /b %errorlevel%
:probe
cl %FLAGS% /Fe:build\probe.exe tests\probe.cpp src\device.cpp %LIBS%
exit /b %errorlevel%
:test
cl %FLAGS% /Fe:build\test.exe tests\test.cpp src\worker.cpp src\device.cpp src\cpu.cpp src\ui.cpp src\diagnostics.cpp build\clock.res %LIBS% || exit /b 1
build\test.exe || exit /b 1
cl %FLAGS% /Fe:build\cpu_test.exe tests\cpu_test.cpp src\cpu.cpp build\clock.res %LIBS% || exit /b 1
build\cpu_test.exe || exit /b 1
cl %FLAGS% /Fe:build\gpu_test.exe tests\gpu_test.cpp || exit /b 1
build\gpu_test.exe || exit /b 1
cl %FLAGS% /Fe:build\cli_test.exe tests\cli_test.cpp src\cli.cpp || exit /b 1
build\cli_test.exe || exit /b 1
cl %FLAGS% /DDEEPCLOCK_LOG_TEST /Fe:build\log_test.exe tests\log_test.cpp src\diagnostics.cpp || exit /b 1
build\log_test.exe || exit /b 1
cl %FLAGS% /DDEEPCLOCK_CONFLICT_TEST /Fe:build\conflict_test.exe tests\conflict_test.cpp src\conflicts.cpp user32.lib advapi32.lib || exit /b 1
build\conflict_test.exe || exit /b 1
cl %FLAGS% /Fe:build\worker_test.exe tests\worker_test.cpp src\worker.cpp src\diagnostics.cpp %LIBS% || exit /b 1
build\worker_test.exe
exit /b %errorlevel%
