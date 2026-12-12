@echo off
rem The setup step: tools\Prepare.ps1 with the arguments given here. RecompLauncher
rem (recomplauncher.json "prepare") and DivaF2nd Setup.exe run it; its progress lines
rem and exit code are those of Prepare.ps1.
powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Prepare.ps1" %*
exit /b %ERRORLEVEL%
