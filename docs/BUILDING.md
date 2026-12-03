# Building DivaF2ndRecomp

`tools\Setup.ps1` runs steps 1 to 6 end to end and skips what is already done:

```bat
powershell -ExecutionPolicy Bypass -File tools\Setup.ps1 -Iso <BLUS31431.iso> [-InstallTools] [-NoFfmpeg] [-Force]
```

The sections below describe what it does, for a manual setup or when a step fails.
Paths are relative to the repository root.

## 1. Tools

Install with `winget`: Python 3.12, CMake, Ninja, LLVM, Visual Studio 2022 Build
Tools (C++ workload), 7-Zip. Create the Python environment:

```bat
py -3.12 -m venv .venv
.venv\Scripts\pip install -r ext\ps3recomp\requirements.txt
```

## 2. Game files

1. Dump your **BLUS-31431** disc to an ISO (a decrypted dump; `tools/Decrypt-PS3Iso.ps1`
   decrypts one that still needs its disc key).
2. Extract it into `game/` with 7-Zip. The "Headers Error" 7-Zip reports is harmless.
3. Decrypt the executable with RPCS3 (used here as a tool only):

```bat
rpcs3.exe --decrypt game\PS3_GAME\USRDIR\EBOOT.BIN
```

This writes `game\PS3_GAME\USRDIR\EBOOT.elf`.

## 3. ps3recomp

```bat
git clone https://github.com/sp00nznet/ps3recomp ext\ps3recomp
git -C ext\ps3recomp checkout e85647a3
git -C ext\ps3recomp apply ..\..\patches-ps3recomp.diff
```

## 4. Lift the game

```bat
set T=ext\ps3recomp\tools
set ELF=game\PS3_GAME\USRDIR\EBOOT.elf
.venv\Scripts\python %T%\ppu_loader.py %ELF% -o analysis
.venv\Scripts\python %T%\find_functions.py %ELF% --seed-json analysis\EBOOT.functions.json --output analysis\functions.json
.venv\Scripts\python %T%\ppu_lifter.py %ELF% --functions analysis\functions.json --hle-stubs analysis\EBOOT.imports.json --output port\recompiled
.venv\Scripts\python tools\patch_lift.py
```

`patch_lift.py` renames the functions the port overrides (`port/game_hooks.cpp`).
Then lift the two SPU programs embedded in the executable into `port/spu/`:

```bat
set SPU_ALLOW_DATA_WORDS=1
.venv\Scripts\python %T%\build_spu_workloads.py --input %ELF% --lifted port\spu --out port\spu\spu_workloads.c --constructor
```

## 5. libsre from your firmware

The game's file system (FIOS) feeds an SPU task through SPURS lock-free queues
that only Sony's `libsre` implements. It is lifted from your own firmware:

1. Download the official PS3 system update (`PS3UPDAT.PUP`) from Sony.
2. `rpcs3.exe --installfw PS3UPDAT.PUP`
3. `rpcs3.exe --decrypt <rpcs3>\dev_flash\sys\external\libsre.sprx` gives `libsre.prx`.
4. `.venv\Scripts\python tools\gen_libsre.py libsre.prx` writes `port/prx_libsre/`.

## 6. Movies (optional)

Put an LGPL shared build of FFmpeg in `ext\ffmpeg` (`bin`, `include`, `lib`).
`build.cmd` copies its DLLs next to the executable.

## 7. Build and run

```bat
build.cmd
run.cmd
```

`build.cmd` builds `port\build\MyGameRecomp.exe` (RelWithDebInfo, two jobs; set
`BUILD_JOBS` for more if you have the memory). `run.cmd` sets the runtime
switches the game needs and the safety limits described in the README.

## Debug switches

All are environment variables read by the port or the runtime:

| Variable | Effect |
| --- | --- |
| `DIVA_FPS=1` | Print the frame rate every 5 s |
| `PAD_FILE=<path>` | Press the button mask written to that file |
| `DIVA_BATCH_FILE=<path>` | Print the next frame's draw list when the file appears |
| `DIVA_HIDE_FILE=<path>` | Skip draws: indices, `tHEX` (texture) or `fHEX` (fragment program) |
| `DIVA_MEMDUMP_FILE=<path>` | Dump RSX memory ranges listed in the file |
| `FP_SHOW=<expr>` + `FP_TEX_FP=<hex>` | Replace a fragment program's colour with an HLSL expression |
| `DIVA_60FPS=1` | Experimental 60 fps patch (~60 fps everywhere; 2D animations still 2x fast) |
| `DIVA_RAMDIFF=<path>` | While the file exists, print the values that move by `DIVA_RAMDIFF_STEP` (default 2) each frame |
| `DIVA_F8_AT=<frame>` | Press F8 (mark an animation: frames and memory diff in `f8\`) at that frame |
| `PAD_SDL=0` | Do not load SDL2 (PlayStation controllers) |
| `RSX_OVERLAP=0` | Wait for the GPU at the start of each frame (on by default in `run.cmd`) |
| `CULL_OFF=1` | Draw everything double-sided (ignore the guest's face culling) |
