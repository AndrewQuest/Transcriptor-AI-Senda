@echo off
setlocal
cd /d "%~dp0\..\.."
if not defined VSINSTALL for /f "delims=" %%i in ('call "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "VSINSTALL=%%i"
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist artifacts\native-host mkdir artifacts\native-host
rc /nologo /fo artifacts\native-host\Senda.res migration\native\Senda.rc || exit /b 1
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /Iartifacts\blood /Iartifacts\native-deps /Foartifacts\native-host\ /Feartifacts\native-host\Senda.exe migration\native\main.cpp migration\native\platform.cpp artifacts\native-host\Senda.res artifacts\blood\senda_blood.lib /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTINPUT:migration\native\assets\app.manifest || exit /b 1

if /i not "%~1"=="test" exit /b 0
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /W4 /Iartifacts\blood /Foartifacts\native-host\platform_test.obj /Feartifacts\blood\platform_test.exe migration\native\platform_test.cpp artifacts\blood\senda_blood.lib || exit /b 1
artifacts\blood\platform_test.exe || exit /b 1
