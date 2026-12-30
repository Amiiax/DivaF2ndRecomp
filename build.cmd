@echo off
rem Configure and build the Project Diva F 2nd port with clang (LLVM-MinGW) + Ninja,
rem all from the private toolchain\ that tools\Setup.ps1 downloads: no Visual Studio.
rem Usage: build.cmd [Release|RelWithDebInfo|Debug]
setlocal
set CONFIG=%1
if "%CONFIG%"=="" set CONFIG=Release
set ROOT=%~dp0
if not exist "%ROOT%toolchain\path.txt" (echo The build tools are missing: run tools\Setup.ps1 first. & exit /b 1)
rem path.txt is UTF-8: the folder may have accents.
chcp 65001 >nul
set /p TOOLPATH=<"%ROOT%toolchain\path.txt"
set PATH=%TOOLPATH%;%ROOT%ext\python;%PATH%
rem Python's UTF-8 mode for the generators CMake runs (see tools\Setup.ps1).
set PYTHONUTF8=1
rem Settings of other development tools on this PC, which clang, CMake and Python obey.
for %%v in (PYTHONHOME PYTHONPATH CFLAGS CXXFLAGS CPPFLAGS LDFLAGS CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LIBRARY_PATH RCFLAGS CMAKE_GENERATOR CMAKE_TOOLCHAIN_FILE CMAKE_PREFIX_PATH CMAKE_BUILD_TYPE CMAKE_BUILD_PARALLEL_LEVEL DESTDIR NINJA_STATUS) do set "%%v="
rem DIVA_VULKAN=1: also build the Vulkan renderer (DIVA_RENDERER=vulkan picks it at
rem run time), in a folder of its own. Needs tools\Get-Vulkan.ps1 once.
set BUILD=%ROOT%port\build
set VULKAN=
if "%DIVA_VULKAN%"=="1" set BUILD=%ROOT%port\build-vulkan
if "%DIVA_VULKAN%"=="1" set VULKAN=-DPS3RECOMP_RSX_VULKAN=ON "-DPS3RECOMP_VULKAN_INCLUDE_DIR=%ROOT%ext\vulkan\Vulkan-Headers\include" "-Dglslang_DIR=%ROOT%ext\vulkan\glslang-install\lib\cmake\glslang" "-DCMAKE_PREFIX_PATH=%ROOT%ext\vulkan\glslang-install"
rem A build folder left by the old clang-cl toolchain cannot be reused.
if exist "%BUILD%\CMakeCache.txt" findstr /c:"clang-cl" "%BUILD%\CMakeCache.txt" >nul && rmdir /s /q "%BUILD%"
cmake -S "%ROOT%port" -B "%BUILD%" -G Ninja ^
  -DCMAKE_BUILD_TYPE=%CONFIG% ^
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ ^
  -DPS3RECOMP_DIR="%ROOT%ext\ps3recomp" ^
  -DRECOMP_DIR="%ROOT%port\recompiled" ^
  -DPS3RECOMP_FFMPEG_RUNTIME=ON ^
  "-DPython3_EXECUTABLE=%ROOT%ext\python\python.exe" ^
  "-DPS3RECOMP_FFMPEG_INCLUDE_DIR=%ROOT%ext\ffmpeg\include" ^
  "-DPORT_SPU_INPUTS=" %VULKAN% || exit /b 1
rem PORT_SPU_INPUTS stays empty: the SPU images are lifted ahead of time into
rem port\spu (tools\Setup.ps1) and CMake picks them up from there.
rem BUILD_JOBS: as in Age of Calamity, a quarter of the CPU threads stays free so the
rem PC stays usable, and as in PokePark 2, the memory caps it (1.5 GB for Windows,
rem then one job per GB). Set BUILD_JOBS to override.
rem Measured (tools\Measure-BuildRam.ps1, 16 threads, 12 jobs): 3.3 GB peak for all the
rem compilers together, under 0.3 GB a job; 1 GB a job leaves a wide margin.
rem shortcut: 1 GB per job holds for 50k-line chunks, re-measure if the chunks change.
if "%BUILD_JOBS%"=="" for /f %%j in ('powershell -NoProfile -Command "$c=[Environment]::ProcessorCount; $mb=(Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory/1MB; [math]::Max(1,[math]::Min($c-[math]::Floor(($c+3)/4),[math]::Floor(($mb-1536)/1024)))"') do set BUILD_JOBS=%%j
if "%BUILD_JOBS%"=="" set BUILD_JOBS=1
echo Building with %BUILD_JOBS% job(s).
cmake --build "%BUILD%" -j %BUILD_JOBS% || exit /b 1
rem FFmpeg (LGPL shared build in ext\ffmpeg) is loaded at run time for the
rem game's H.264 movies; its DLLs must sit next to the executable.
if exist "%ROOT%ext\ffmpeg\bin\avcodec-*.dll" copy /y "%ROOT%ext\ffmpeg\bin\*.dll" "%BUILD%\" >nul
rem SDL2 (zlib licence, ext\sdl2) is loaded at run time for PlayStation and
rem other non-XInput pads; it must sit next to the executable.
if exist "%ROOT%ext\sdl2\SDL2.dll" copy /y "%ROOT%ext\sdl2\SDL2.dll" "%BUILD%\" >nul
rem DivaF2nd.exe, the double-click launcher, works from the repository root.
rem DIVA_KEEP_LAUNCHER=1 (tools\Prepare.ps1): the release's own DivaF2nd.exe is
rem the one running the build, so it stays as shipped.
if "%DIVA_VULKAN%%DIVA_KEEP_LAUNCHER%"=="" if exist "%ROOT%port\build\DivaF2nd.exe" copy /y "%ROOT%port\build\DivaF2nd.exe" "%ROOT%DivaF2nd.exe" >nul
