# Building DivaF2ndRecomp

The easiest way is `DivaF2nd Setup.exe` in the release zip: a window that runs the steps
below, then the build. In a terminal, `tools\Setup.ps1` runs steps 1 to 7 end to end and
skips what is already done:

```bat
powershell -ExecutionPolicy Bypass -File tools\Setup.ps1 -Iso <BLUS31431.iso> [-Key <.dkey>] [-NoFfmpeg] [-Force]
```

The sections below describe what it does, for a manual setup or when a step fails.
Paths are relative to the repository root.

## 1. Tools

Nothing is installed on Windows and nothing needs admin rights. `Setup.ps1` downloads
its own build tools into `toolchain\` (about 300 MB), each pinned by its SHA-256 and
marked with a `.ready` file once unpacked: LLVM-MinGW (clang 23 with the MinGW-w64
headers and libraries, Direct3D 12 included, so no Visual Studio), CMake, Ninja,
MinGit and 7-Zip. It writes their folders to `toolchain\path.txt`, which `build.cmd`
puts on `PATH`. Delete `toolchain\` to remove them. Python is not taken from the PC: `Setup.ps1` puts the
official embeddable Python 3.12 in `ext\python` and unpacks the wheels
ps3recomp's tools need (`ext\ps3recomp\requirements.txt`) into its
`Lib\site-packages`, each download pinned by its SHA-256. By hand, any Python 3.12
with those packages works in its place.

## 2. Game files

1. Dump your **BLUS-31431** disc to an ISO. An encrypted one (a Redump dump) is decrypted first with
   its disc key: `tools/Decrypt-PS3Iso.ps1 -Iso <iso> -Key <.dkey> -Out <decrypted iso>`
   (`tools/Setup.ps1 -Key <.dkey>` does it for you).
2. Extract it into `game/` with 7-Zip. The "Headers Error" 7-Zip reports is harmless.
3. Decrypt the executable with RPCS3 (used here as a tool only):

```bat
rpcs3.exe --decrypt game\PS3_GAME\USRDIR\EBOOT.BIN
```

This writes `game\PS3_GAME\USRDIR\EBOOT.elf`.

## 3. ps3recomp

`git` is the private MinGit from `toolchain\git\cmd`.

```bat
git clone https://github.com/sp00nznet/ps3recomp ext\ps3recomp
git -C ext\ps3recomp checkout e85647a3
git -C ext\ps3recomp apply ..\..\patches-ps3recomp.diff
```

## 4. Lift the game

```bat
set T=ext\ps3recomp\tools
set ELF=game\PS3_GAME\USRDIR\EBOOT.elf
ext\python\python %T%\ppu_loader.py %ELF% -o analysis
ext\python\python %T%\find_functions.py %ELF% --seed-json analysis\EBOOT.functions.json --output analysis\functions.json
ext\python\python %T%\ppu_lifter.py %ELF% --functions analysis\functions.json --hle-stubs analysis\EBOOT.imports.json --output port\recompiled --chunk-lines 50000
ext\python\python tools\patch_lift.py
```

`patch_lift.py` renames the functions the port overrides (`port/game_hooks.cpp`).
Then lift the two SPU programs embedded in the executable into `port/spu/`:

```bat
set SPU_ALLOW_DATA_WORDS=1
ext\python\python %T%\build_spu_workloads.py --input %ELF% --lifted port\spu --out port\spu\spu_workloads.c --constructor
```

## 5. libsre from your firmware

The game's file system (FIOS) feeds an SPU task through SPURS lock-free queues
that only Sony's `libsre` implements. It is lifted from your own firmware:

1. Download the official PS3 system update (`PS3UPDAT.PUP`) from Sony.
2. `rpcs3.exe --installfw PS3UPDAT.PUP`
3. `rpcs3.exe --decrypt <rpcs3>\dev_flash\sys\external\libsre.sprx` gives `libsre.prx`.
4. `ext\python\python tools\gen_libsre.py libsre.prx` writes `port/prx_libsre/`.

## 6. Movies and PlayStation controllers (optional)

Put an LGPL shared build of FFmpeg in `ext\ffmpeg` (`bin`, `include`, `lib`), and
`SDL2.dll` (zlib license) in `ext\sdl2`. `build.cmd` copies both next to the
executable. Without FFmpeg the movies stay black; without SDL2 only XInput
controllers and the keyboard work.

## 7. Shaders

```bat
ext\python\python tools\extract_shaders.py game\PS3_GAME\USRDIR\rom\shader_ps3.farc shaders
```

writes every vertex and fragment program of the game to `shaders\`. After the build,
`port\build\MyGameRecomp.exe --prepare-shaders shaders` (run from the repository root)
compiles them all into `shadercache\` in about 20 seconds, so no song freezes the first
time it meets a shader. Fragment programs are prepared twice, with texture unit 5 as a 2D
texture and as the environment cube map the game binds there. The game does the same on
its first start when its cache lacks the `prepared-*` mark (RecompLauncher's own cache
folder, a cleared cache, a new build); it then takes that long to open once.

## 8. Build and run

```bat
build.cmd
run.cmd
```

`build.cmd` builds `port\build\MyGameRecomp.exe` with clang from `toolchain\` (Release; the
lifted code at `-O1` without debug info, as Age of Calamity does, the rest at `-O2` with line
tables in a PDB for crash reports). Compile jobs: three quarters of the CPU threads, capped
by memory (one job per GB above the first 1.5 GB); `BUILD_JOBS` overrides it. Measured on 16 threads:
a full build in under 3 minutes, 3.3 GB peak for 12 jobs. It copies `DivaF2nd.exe`, the
double-click launcher, to the repository root. `run.cmd` and the launcher set
the runtime switches the game needs and the safety limits described in the
README. Player settings are read from `settings.ini` (the F1 options menu writes
it); an environment variable already set wins over it.

## RecompLauncher and releases

`recomplauncher.json` describes the game for [RecompLauncher](https://recomplauncher.com).
Its setup step is `DivaF2nd.exe --prepare --game=<iso or folder> [--dkey=<disc key>]`, which
runs `tools\Prepare.ps1` without a window: `Setup.ps1`, then `build.cmd`, with `progress`
lines. It writes `port\build\prepare.done` (a hash of the port's sources) when the build
is finished, and exits at once with "Already built" when that hash still matches.

When RecompLauncher starts the game it sets `RECOMPLAUNCHER_DATA`; `DivaF2nd.exe` then keeps
`settings.ini`, `keys.ini`, the saves (`PS3_GAMEDATA_ROOT`), the shader cache
(`RSX_SHADER_CACHE`) and `logs\run.log` in that folder, and waits for the game to exit.

`tools\Package-Release.ps1 -Version <version>` makes the release zip
(`DivaF2ndRecomp-<version>-Windows-x64.zip`): the committed sources, `recomplauncher.json`
and a fresh `DivaF2nd.exe` and `DivaF2nd Setup.exe` (`tools\setup\Setup.cs`, built with
the C# compiler that ships with Windows) at the top. Attach it to the GitHub release.

## Vulkan renderer (optional, in progress)

Direct3D 12 is the renderer to play with. A Vulkan one is being brought to the same
level: it is what a native Linux or an Android port needs. To build both into one
executable, in a folder of its own (`port\build-vulkan\`):

```bat
powershell -ExecutionPolicy Bypass -File tools\Get-Vulkan.ps1
set DIVA_VULKAN=1
build.cmd
```

`Get-Vulkan.ps1` downloads the Vulkan headers and glslang (pinned commits) into
`ext\vulkan` and builds glslang, once. Then set `DIVA_RENDERER=vulkan` before starting
`port\build-vulkan\MyGameRecomp.exe game\PS3_GAME\USRDIR\EBOOT.elf` to use Vulkan; without
it that executable draws with Direct3D 12.

## Linux (experimental)

`tools/setup-linux.sh` does everything `Setup.ps1`, `Get-Vulkan.ps1` and `build.cmd` do on
Windows, with the same pinned versions; run it again after a failure or an update, it skips
what is done. The packages to install first are at the top of the script.

```sh
tools/setup-linux.sh <BLUS31431.iso, or the extracted disc> [<disc key .dkey>]
./DivaF2nd
```

RPCS3 (an AppImage, kept in `ext/rpcs3-linux` with settings of its own) opens a window to
install the firmware: answer Yes. Compile jobs are counted as on Windows (section 8);
`BUILD_JOBS` overrides them. SteamOS is read-only and has no compiler: build in a container (`distrobox`)
or on another PC, then copy the folder. Linux from 2022 on is needed (glibc 2.34).

The game there draws with Vulkan, sounds and takes controllers through SDL2, and draws its F1
menu with Cairo and Pango (`port/menu_sdl.h`, `port/gfx.h`, `port/gfx_cairo.h`). HD textures are not available.

The same executable can be built from Windows, once `Setup.ps1` and `Get-Vulkan.ps1` have run,
with the folders of `toolchain\path.txt` first on `PATH`, at the repository root:

```bat
ext\python\python tools\linux_sysroot.py
set R=%CD:\=/%
set X=-G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_TOOLCHAIN_FILE=%R%/port/cmake/linux-cross.cmake"
set V=%R%/ext/vulkan
cmake -S ext/vulkan/glslang -B ext/vulkan/glslang-build-linux %X% "-DCMAKE_INSTALL_PREFIX=%V%/glslang-install-linux" -DENABLE_OPT=ON -DENABLE_GLSLANG_BINARIES=OFF -DGLSLANG_TESTS=OFF -DBUILD_SHARED_LIBS=OFF
cmake --build ext/vulkan/glslang-build-linux
cmake --install ext/vulkan/glslang-build-linux
cmake -S port -B port/build-linux %X% "-DPython3_EXECUTABLE=%R%/ext/python/python.exe" "-Dglslang_DIR=%V%/glslang-install-linux/lib/cmake/glslang" "-DCMAKE_FIND_ROOT_PATH=%V%/glslang-install-linux;%R%/ext/linux-sysroot"
cmake --build port/build-linux --target MyGameRecomp -j 2
```

`linux_sysroot.py` downloads the development files of Debian 12 (440 MB, checked by their
SHA-256) into `ext/linux-sysroot`. Some files of the game need 2.7 GB of memory each, hence
two jobs. For the movies, put FFmpeg's Linux libraries next to the executable.

## Android (experimental)

`tools\Make-Android.ps1` makes the app from a game already built for this PC, with tools of its
own in `ext\android` (Google's NDK and SDK, Java, SDL2, FFmpeg; pinned and checked). With
`-Install` it also puts the app and the game on the phone plugged in by USB:

```powershell
powershell -ExecutionPolicy Bypass -File tools\Make-Android.ps1 -Install
```

The app holds the game's code: it is for your own devices. It needs Android 10, Vulkan 1.1 and about
6 GB. The top of the script says how to turn on USB debugging, and how to do without it. The game's
files, saves, `settings.ini` and `run.log` are in `Android/media/org.divaf2nd`, laid out like this
folder; an `env.txt` there (`NAME=value` lines) sets the switches below.

Everything is the Linux version's but the window (`android/java`), the text (`port/gfx_android.h`)
and the pad on the screen (`port/touch.h`, rules in `port/touch_pad.h`).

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
| `DIVA_60FPS=0` | Native 30 fps instead of the default 60 fps patch |
| `DIVA_RAMDIFF=<path>` | While the file exists, print the values that move by `DIVA_RAMDIFF_STEP` (default 2) each frame |
| `DIVA_F8_AT=<frame>` | Press F8 (mark an animation: frames and memory diff in `f8\`) at that frame |
| `PAD_SDL=0` | Do not load SDL2 (PlayStation controllers) |
| `RSX_OVERLAP=0` | Wait for the GPU at the start of each frame (on by default in `run.cmd`) |
| `CULL_OFF=1` | Draw everything double-sided (ignore the guest's face culling) |
| `PS3_FULLSCREEN=1` | Start in borderless fullscreen |
| `PS3_WINDOW_SIZE=<W>x<H>` | Client size of the window (the image is scaled to it) |
| `D3D12_VSYNC=0` | Present without waiting for the vblank |
| `DIVA_RENDERER=vulkan` | The Vulkan renderer, in a build that has it (above) |
| `PS3RECOMP_VK_PERF=1` | Vulkan: time, draws, passes and GPU waits per frame, every 120 frames |
| `PS3_TITLE_STATS=1` | Frame rate, draw count and size in the title bar |
| `PS3_MUTE=1` | Silence at the audio device (unattended runs) |
| `PS3_WINDOW_BACKGROUND=1` | Open the window behind the others, without focus |
| `DIVA_SETTINGS=<path>` | Settings file (default: `settings.ini` at the repository root) |
| `DIVA_NO_MENU=1` | No F1 options menu |
