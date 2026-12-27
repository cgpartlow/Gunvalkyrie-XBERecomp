@echo off
rem Builds renderer_test (tests\renderer_test.cpp) and runs it: the renderers on a made-up scene, without the game.
rem   tests\run.bat                every check
rem   tests\run.bat vulkan zoom    the checks with these words in their names
setlocal
cd /d "%~dp0.."
title Renderer test
set "OUT=%CD%\out\build\release"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" echo   Visual Studio was not found. Run build.bat first. & goto :fail
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR echo   Visual Studio with the C++ workload was not found. Run build.bat first. & goto :fail
rem the same tools as build.bat's, so both use one build folder
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
set "VSCMAKE=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%VSCMAKE%\CMake\bin;%VSCMAKE%\Ninja;%VSDIR%\VC\Tools\Llvm\x64\bin;%PATH%"
if exist "%ProgramFiles%\LLVM\bin\clang++.exe" set "PATH=%ProgramFiles%\LLVM\bin;%PATH%"
echo.
echo   Building the renderer test ...
cmake --preset release >nul
if errorlevel 1 goto :fail
cmake --build out\build\release --target renderer_test
if errorlevel 1 goto :fail
echo.
echo   Running it. A small window opens and closes for each run, for a minute or two.
echo.
"%OUT%\renderer_test.exe" %*
set "FAILED=%ERRORLEVEL%"
echo.
if not defined CI pause
exit /b %FAILED%

:fail
echo.
echo   The renderer test was not built. Read the last message above.
echo.
if not defined CI pause
exit /b 1
