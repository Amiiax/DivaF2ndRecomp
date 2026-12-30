@echo off
rem DivaF2nd Setup.exe's side jobs (report, shortcut, stop): tools\setup-tasks.ps1.
set "PATH=%PATH%;%SystemRoot%\System32;%SystemRoot%\System32\WindowsPowerShell\v1.0"
powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0setup-tasks.ps1" %*
exit /b %ERRORLEVEL%
