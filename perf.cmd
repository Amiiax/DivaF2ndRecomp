@echo off
rem Same as run.cmd, but logs frame timings (PERF=1, DIVA_FPS=1) to perf.log.
setlocal
set ROOT=%~dp0
set PERF=1
set DIVA_FPS=1
(echo DIVA_60FPS=%DIVA_60FPS% & powercfg /getactivescheme & date /t & time /t) > "%ROOT%perf.log"
call "%ROOT%run.cmd" %* >> "%ROOT%perf.log" 2>&1
