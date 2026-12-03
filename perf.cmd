@echo off
rem Same as run.cmd with the 60 fps patch, but logs frame timings (PERF=1,
rem DIVA_FPS=1) to perf.log. "perf.cmd 0" runs at the native 30 fps instead.
setlocal
set ROOT=%~dp0
set PERF=1
set DIVA_FPS=1
set DIVA_60FPS=1
if "%~1"=="0" set DIVA_60FPS=
rem "perf.cmd gpu": also time every shader on the GPU ([GPUPROF] lines).
if /i "%~1"=="gpu" set PERF_GPU=1
(echo DIVA_60FPS=%DIVA_60FPS% & powercfg /getactivescheme & date /t & time /t) > "%ROOT%perf.log"
call "%ROOT%run.cmd" >> "%ROOT%perf.log" 2>&1
