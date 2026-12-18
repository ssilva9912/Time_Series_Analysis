@echo off
rem Builds build\tsa.exe and runs the offline tests. Needs Visual Studio or its Build Tools.
setlocal
cd /d "%~dp0"
where cl >nul 2>nul && goto build
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
where cl >nul 2>nul || (echo No C compiler found. Install the Visual Studio Build Tools with the C++ workload. & exit /b 1)
:build
if not exist build mkdir build
set FLAGS=/nologo /std:c11 /O2 /W4 /MT /D_CRT_SECURE_NO_WARNINGS /Fobuild\
rc /nologo /fo build\ui.res src\ui.rc || exit /b 1
cl %FLAGS% /Febuild\tsa.exe src\main.c src\model.c src\feed.c src\store.c src\score.c src\events.c src\rivals.c src\outlook.c src\ui.c build\ui.res winhttp.lib ws2_32.lib shell32.lib user32.lib || exit /b 1
rem The same program without a console window, for scheduled runs.
link /nologo /OUT:build\tsaw.exe /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup build\main.obj build\model.obj build\feed.obj build\store.obj build\score.obj build\events.obj build\rivals.obj build\outlook.obj build\ui.obj build\ui.res winhttp.lib ws2_32.lib shell32.lib user32.lib || exit /b 1
cl %FLAGS% /Febuild\test.exe tests\test.c src\model.c src\feed.c src\store.c src\score.c src\events.c src\rivals.c src\outlook.c winhttp.lib || exit /b 1
build\test.exe || exit /b 1
