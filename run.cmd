@echo off
rem Launch the Project DIVA F 2nd port with the runtime switches it needs.
rem Usage: run.cmd [extra args]
setlocal
set ROOT=%~dp0
rem lv2 lwcond semantics (no spurious wakeups) -- PvOsageManager relies on it.
set PS3_LWCOND_BLOCKING=1
rem Consume audio blocks evenly (5.33 ms each): the game's mixer writes one
rem block per notification and played every other block silent otherwise.
set PS3_AUDIO_EVEN_PACE=1
"%ROOT%port\build\MyGameRecomp.exe" "%ROOT%game\PS3_GAME\USRDIR\EBOOT.elf" %*
