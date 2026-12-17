@echo off
rem Starts Gunvalkyrie in debug mode, for reporting a visual glitch:
rem   F3 captures the frame on screen (its draws and their state, the shaders made for them, each render target and
rem   texture as images) into capture\HHMMSS beside the exe, and writes the game threads' stacks to the log.
rem   F4 marks a moment in the log. The clock at the top right is the log's: the time since the game started.
rem   XBE_CAPTURE_DIR : where F3 captures to, beside the exe
rem   XBE_LOG_ALL     : the log keeps its information and warning lines (logs\gunvalkyrie.log)
rem   XBE_D3D12_DEBUG : the Direct3D 12 debug layer explains failed pipelines in the log; it needs the Windows
rem                     optional feature "Graphics Tools" (without it the game runs as usual) and costs some speed
rem Works beside Gunvalkyrie.exe (a release) or in the repository (the build in out\build\release).
setlocal
cd /d "%~dp0"
set "EXE=Gunvalkyrie.exe"
if not exist "%EXE%" if exist "out\build\release\%EXE%" cd /d "out\build\release"
if not exist "%EXE%" (echo %EXE% was not found: run build.bat first. & pause & exit /b 1)
set "XBE_CAPTURE_DIR=capture"
set "XBE_LOG_ALL=1"
set "XBE_D3D12_DEBUG=1"
start "" "%CD%\%EXE%"
