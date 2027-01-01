@echo off
set "GAME_EXE=Gunvalkyrie"
cd /d "%~dp0"
set "OUT=out\build\release"
rem one name for every release, so releases/latest/download/%GAME_EXE%-XBERecomp.zip stays a working link
set "ZIP=%GAME_EXE%-XBERecomp.zip"
where 7z >nul 2>nul || if exist "%ProgramFiles%\7-Zip\7z.exe" set "PATH=%ProgramFiles%\7-Zip;%PATH%"
where 7z >nul 2>nul || (echo 7-Zip not found: install it from https://www.7-zip.org & exit /b 1)
set "D3DCOMPILER=%ProgramFiles(x86)%\Windows Kits\10\Redist\D3D\x64\d3dcompiler_47.dll"
if not exist "%D3DCOMPILER%" (echo d3dcompiler_47.dll not found: install the Windows SDK from the Visual Studio Installer & exit /b 1)
rem the Visual C++ runtime beside the executable, so a fresh Windows install needs nothing more
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
for /d %%v in ("%VSDIR%\VC\Redist\MSVC\1*") do for /d %%c in ("%%v\x64\Microsoft.VC*.CRT") do set "VCRUNTIME=%%c"
if not exist "%VCRUNTIME%\vcruntime140.dll" (echo Visual C++ runtime not found: install Visual Studio with the C++ workload & exit /b 1)
rem always built first, so the zip never holds an executable older than the source; only what changed is built again.
rem RELEASING: build.bat does not ask whether to play
set "RELEASING=1"
call build.bat
if errorlevel 1 set "RELEASING=" & echo   The build failed: no release was made. & exit /b 1
set "RELEASING="
rem the configure step writes where the SDK is
if not exist "%OUT%\sdk_dir.txt" cmake --preset release >nul || exit /b 1
if not exist "%OUT%\sdk_dir.txt" echo %OUT%\sdk_dir.txt was not written, update the SDK. && exit /b 1
set /p SDK=<out\build\release\sdk_dir.txt
rem the version the updater in the game goes by (src\common\update.h): version.txt, in the zip beside the exe. Players
rem are offered a release when its GitHub tag is a higher version than their version.txt
set "VERSION="
if exist version.txt set /p VERSION=<version.txt
echo.
echo   Which version is this release? Use the same number as its GitHub tag: 1.0.1 for the tag v1.0.1.
set "ANSWER="
if not defined CI set /p "ANSWER=  Version, or Enter for %VERSION%: "
if defined ANSWER set "VERSION=%ANSWER%"
if not defined VERSION echo   No version was given. && exit /b 1
>version.txt echo %VERSION%
del /q "%ZIP%" 2>nul
rem an empty assets folder beside the exe, where the game (files or .iso) goes
rd /s /q "%OUT%\release" 2>nul
mkdir "%OUT%\release\assets"
rem only the runtime DLLs the executables import; xbe_recomp.exe needs its own copy, Windows only looks beside the
rem exe it starts. msvcp140.dll needs vcruntime140_1.dll too: without it the setup stops on a PC that has no Visual C++
rem runtime of its own
del /q "%OUT%\compiler\*.dll" 2>nul
for %%f in (msvcp140 vcruntime140 vcruntime140_1) do copy /y "%VCRUNTIME%\%%f.dll" "%OUT%\compiler\" >nul
rem the compiler folder without its work folder: no game code goes in the zip, the first start builds it; DXC's
rem dxcompiler.dll and dxil.dll, which the Vulkan renderer compiles its shaders with (the build copies them beside the
rem exe); the fonts, the upscaled UI's among them (IPA Font License, see fonts\README.md); the pictures the port's own
rem menus and windows are drawn with (see art\README.md), without the scripts that make them
7z a "%ZIP%" ".\%OUT%\%GAME_EXE%.exe" ".\%OUT%\release\assets" ".\%OUT%\compiler" ".\%OUT%\dxcompiler.dll" ".\%OUT%\dxil.dll" .\README.md .\version.txt .\run_debug.bat .\fonts .\art "%SDK%\THIRD_PARTY.txt" .\LICENSE "%D3DCOMPILER%" "%VCRUNTIME%\msvcp140.dll" "%VCRUNTIME%\vcruntime140.dll" "%VCRUNTIME%\vcruntime140_1.dll" -xr!work -xr!blender
if errorlevel 1 exit /b 1
rem the list of shaders play has needed so far (recipes, none of the game's code): a new install compiles them in the
rem background on its first start (sdk/runtime/gpu/shader_warm.h)
if exist "%OUT%\shaders.list" 7z a "%ZIP%" ".\%OUT%\shaders.list" >nul
rem and the pipelines (render states, none of the game's code), made in the background once those are
if exist "%OUT%\pipelines.list" 7z a "%ZIP%" ".\%OUT%\pipelines.list" >nul
echo.
echo   %ZIP% is ready: no game files or game code are in it, attach it to a GitHub release.
echo   Tag the release v%VERSION% on GitHub, with this one zip and the native-linux branch's tar.gz. GitHub adds the Linux Proton
echo   download to it a few minutes after it is published. A pre-release is not offered to players as an update.
