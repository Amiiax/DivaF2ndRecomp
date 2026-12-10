@echo off
rem Configure and build the Project Diva F 2nd port with clang-cl + Ninja.
rem Usage: build.cmd [Release|RelWithDebInfo|Debug]
setlocal
set CONFIG=%1
if "%CONFIG%"=="" set CONFIG=RelWithDebInfo
set ROOT=%~dp0
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
rem Python's UTF-8 mode for the generators CMake runs (see tools\Setup.ps1).
set PYTHONUTF8=1
set PATH=C:\Program Files\LLVM\bin;C:\Program Files\CMake\bin;%LOCALAPPDATA%\Microsoft\WinGet\Links;%ROOT%ext\python;%PATH%
cmake -S "%ROOT%port" -B "%ROOT%port\build" -G Ninja ^
  -DCMAKE_BUILD_TYPE=%CONFIG% ^
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DPS3RECOMP_DIR="%ROOT%ext\ps3recomp" ^
  -DRECOMP_DIR="%ROOT%port\recompiled" ^
  -DPS3RECOMP_FFMPEG_RUNTIME=ON ^
  "-DPython3_EXECUTABLE=%ROOT%ext\python\python.exe" ^
  "-DPS3RECOMP_FFMPEG_INCLUDE_DIR=%ROOT%ext\ffmpeg\include" ^
  "-DPORT_SPU_INPUTS=" || exit /b 1
rem PORT_SPU_INPUTS stays empty: the SPU images are lifted ahead of time into
rem port\spu (tools\Setup.ps1) and CMake picks them up from there.
rem The lifted PPU sources are ~40 MB each; compiling them all at once exhausts
rem RAM. BUILD_JOBS defaults to one job per 4 GB above the first 4 GB (1 job on
rem 8 GB, 2 on 16 GB), at most one per CPU thread. Set it to override.
rem shortcut: 4 GB per job is an estimate for 150k-line chunks, re-measure if it OOMs.
if "%BUILD_JOBS%"=="" for /f %%j in ('powershell -NoProfile -Command "[math]::Max(1,[math]::Min([Environment]::ProcessorCount,[math]::Floor(((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory/1GB-4)/4)))"') do set BUILD_JOBS=%%j
if "%BUILD_JOBS%"=="" set BUILD_JOBS=1
echo Building with %BUILD_JOBS% job(s).
cmake --build "%ROOT%port\build" -j %BUILD_JOBS% || exit /b 1
rem FFmpeg (LGPL shared build in ext\ffmpeg) is loaded at run time for the
rem game's H.264 movies; its DLLs must sit next to the executable.
if exist "%ROOT%ext\ffmpeg\bin\avcodec-*.dll" copy /y "%ROOT%ext\ffmpeg\bin\*.dll" "%ROOT%port\build\" >nul
rem SDL2 (zlib licence, ext\sdl2) is loaded at run time for PlayStation and
rem other non-XInput pads; it must sit next to the executable.
if exist "%ROOT%ext\sdl2\SDL2.dll" copy /y "%ROOT%ext\sdl2\SDL2.dll" "%ROOT%port\build\" >nul
rem DivaF2nd.exe, the double-click launcher, works from the repository root.
rem DIVA_KEEP_LAUNCHER=1 (tools\Prepare.ps1): the release's own DivaF2nd.exe is
rem the one running the build, so it stays as shipped.
if "%DIVA_KEEP_LAUNCHER%"=="" if exist "%ROOT%port\build\DivaF2nd.exe" copy /y "%ROOT%port\build\DivaF2nd.exe" "%ROOT%DivaF2nd.exe" >nul
