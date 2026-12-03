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
rem Root of the guest filesystem for BOTH file layers (cellFs and sys_fs). Unset,
rem sys_fs resolved /dev_bdvd/... against the current directory, so the save
rem icon was not found and creating the system data failed.
set PS3_VFS_ROOT=%ROOT%game
rem The emulated GPU records frame N while the host GPU still draws frame N-1
rem (instead of waiting for it).
if "%RSX_OVERLAP%"=="" set RSX_OVERLAP=1
rem 60 fps (RPCS3 patch, game_hooks.cpp): OFF. Menus and gameplay hold ~60 fps,
rem but some animations run 2x fast (RPCS3's note). Set DIVA_60FPS=1 to try it.
rem F8 in the game window marks an animation that looks wrong: time, 4 frames
rem and a memory diff of 2x counters go to f8\ (port/game_hooks.cpp).
rem Keyboard layout (button = key lines).
if "%PAD_KEYMAP_FILE%"=="" set PAD_KEYMAP_FILE=%ROOT%keys.ini
rem Safety caps (port/main.cpp): the process runs in a job object limited to
rem PS3_CPU_CAP percent of the machine (default 50) and PS3_MEM_CAP_MB of
rem memory (default 6144), at below-normal priority. Unlimited runs powered
rem the laptop off twice. Set either to 0 to lift it.
if "%PS3_CPU_CAP%"=="" set PS3_CPU_CAP=50
if "%PS3_MEM_CAP_MB%"=="" set PS3_MEM_CAP_MB=6144
"%ROOT%port\build\MyGameRecomp.exe" "%ROOT%game\PS3_GAME\USRDIR\EBOOT.elf" %*
