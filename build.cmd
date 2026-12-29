@echo off
setlocal
cd /d "%~dp0"

where cl >nul 2>&1
if not errorlevel 1 goto :have_cl

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :no_vs
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
if not defined VSINSTALL goto :no_vs
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
goto :have_cl

:no_vs
echo Could not find MSVC cl.exe or Visual Studio x64 build tools. Run from a Visual Studio x64 Developer Command Prompt.
exit /b 1

:have_cl
if not exist build mkdir build

set FLAGS=/nologo /O2 /MT /EHsc /std:c++17 /utf-8 /W4 /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /Brepro
set LINKFLAGS=/NOLOGO /DEBUG:NONE /NOCOFFGRPINFO

cl %FLAGS% src\test.cpp /Fobuild\test.obj /Fe:build\test.exe /link %LINKFLAGS%
if errorlevel 1 exit /b 1

build\test.exe
if errorlevel 1 exit /b 1

cl %FLAGS% /LD src\bridge.cpp /Fobuild\agent_bridge.obj /Fe:build\agent_bridge.dll /link %LINKFLAGS% user32.lib
if errorlevel 1 exit /b 1

echo Build succeeded: build\agent_bridge.dll
