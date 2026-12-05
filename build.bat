@echo off
rem Builds Refined Chess with the Microsoft C compiler (Visual Studio 2019/2022).
setlocal
cd /d "%~dp0"

where cl >nul 2>nul
if not errorlevel 1 goto build

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto novs
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
where cl >nul 2>nul
if errorlevel 1 goto novs

:build
set CFLAGS=/nologo /utf-8 /std:c11 /O2 /Oi /GL /W4 /wd4996 /D_CRT_SECURE_NO_WARNINGS /DNDEBUG /Isrc\engine
set ENGINE=src\engine\*.c

rem each program gets its own object folder: both have a main.c
if not exist build\gui mkdir build\gui
if not exist build\cli mkdir build\cli

cl %CFLAGS% /Fobuild\gui\ /Fe:RefinedChess.exe src\gui\*.c %ENGINE% /link /LTCG /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib
if errorlevel 1 goto fail
cl %CFLAGS% /Fobuild\cli\ /Fe:refined-cli.exe src\cli\*.c %ENGINE% /link /LTCG
if errorlevel 1 goto fail

echo.
echo Build OK:  RefinedChess.exe  (the game)    refined-cli.exe  (perft / bench / selfplay / UCI)
exit /b 0

:novs
echo Could not find the Visual Studio C compiler.
echo Install Visual Studio (or Build Tools) with "Desktop development with C++".
exit /b 1

:fail
echo Build FAILED.
exit /b 1
