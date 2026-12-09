<div align="center">

<img src="assets/icon.png" width="140" alt="DivaF2ndRecomp icon">

# DivaF2ndRecomp

### Hatsune Miku: Project DIVA F 2nd, running natively on Windows

A static recompilation of the PlayStation 3 game: its PowerPC code is translated to C ahead of time<br>
and compiled into a native Windows program, with the PS3 system libraries reimplemented on top of Direct3D 12.

[![Platform](https://img.shields.io/badge/platform-Windows%20x64-blue?style=for-the-badge)](#requirements)
[![License](https://img.shields.io/badge/license-MIT-brown?style=for-the-badge)](LICENSE)
[![Status](https://img.shields.io/badge/status-early%20work-orange?style=for-the-badge)](#status)

**[Status](#status) · [Building](#building) · [Controls](#controls) · [FAQ](#faq) · [Legal](#legal)**

</div>

> [!IMPORTANT]
> **No game files are included.** You need your own dump of the US disc, **BLUS-31431**.
> The repository holds the port's own code and patches only: nothing generated from the game or from Sony's firmware.

> [!NOTE]
> **Early work.** The game boots, plays songs from start to finish and saves, but there are visual bugs and no release build yet.
> There is no download: you build it yourself from your own copy of the game.

<br>

## Status

- **Native code**: about 20,600 PPU functions recompiled to C. The game's two small SPU programs still run in ps3recomp's SPU interpreter.
- **Direct3D 12 renderer**: RSX command stream, vertex and fragment programs translated to HLSL at run time.
- **Playable**: title screen, save creation, Home menu, song select, rhythm game with notes and HUD, result screen.
- **Audio**: music and sound effects through WASAPI.
- **Movies**: H.264 decoding through FFmpeg (LGPL, loaded at run time).
- **Input**: Xbox (XInput) and PlayStation controllers (DualShock 4, DualSense, through SDL2), keyboard.

| Area | State |
| --- | --- |
| Boot, menus, saves | Works |
| Rhythm game | Works |
| 60 fps | On by default (`DIVA_60FPS=0` for the native 30 fps). Songs with one character hold 60 fps; with three, a laptop GPU may dip to ~53 fps |
| 3D characters | Work (drawn double-sided as a workaround) |
| Opening movie | Plays |
| Home menu, effects | Works (cube icons and glitter particles) |


<br>

## Building

The build turns **your** copy of the game into source code on your machine, then compiles it.

In PowerShell, from the repository root:

```bat
powershell -ExecutionPolicy Bypass -File tools\Setup.ps1 -Iso <your BLUS-31431 dump> -InstallTools
build.cmd
```

<img src="assets/icon.png" width="48" align="left" alt="DivaF2nd.exe icon">

Then double-click **`DivaF2nd.exe`** at the repository root to play. `build.cmd` puts it there; it
starts the game with the right settings and no console window, and writes the game's output to
`run.log` / `run.err`. `run.cmd` does the same from a terminal, with the output on screen.
It first opens an options window: frame rate (60 or the original 30 fps), windowed or
fullscreen, and window size. The choices are saved in `settings.ini`. In the game,
<kbd>F1</kbd> opens the options menu over the game and pauses it. It works with a controller
(d-pad, Cross, Circle, L1/R1), the keyboard or the mouse. It covers display (mode, window size,
VSync, FPS counter), game (frame rate, pause in background, launcher window), audio (volume,
mute in background) and the keyboard keys (`keys.ini`). The frame rate applies at the next start.
<kbd>F11</kbd> or <kbd>Alt</kbd>+<kbd>Enter</kbd> switches between windowed and fullscreen.
<br clear="left">

`tools\Setup.ps1` installs the missing tools with winget and extracts your disc. It downloads
RPCS3 (used as a decryption tool only) and Sony's official PS3 system update, then generates
the port's sources from your game and firmware. Each finished step is skipped, so you can
rerun it after a failure. [docs/BUILDING.md](docs/BUILDING.md) explains each step.

### Requirements

- **System**: Windows 10 or 11, 64-bit.
- **Graphics**: a Direct3D 12 GPU.
- **Memory**: 16 GB. The recompiled sources are large; the build runs two compile jobs at a time by default (`BUILD_JOBS`).
- **Tools**: Visual Studio 2022 Build Tools, LLVM (clang-cl), CMake, Ninja, Python 3.12, 7-Zip.
- **Disk space**: about 5 GB for the extracted game, 1.3 GB for the build.
- **Game**: a decrypted dump of BLUS-31431.

<br>

## Controls

A controller is used when one is connected: Xbox pads through XInput, PlayStation pads (DualShock 4, DualSense,
USB or Bluetooth) and other controllers through SDL2. On a PlayStation pad, Options is Start and Share or the
touchpad click is Select. `PAD_SDL=0` turns SDL2 off. The keyboard works when the game window has focus.

<table>
<tr><th>PS3 button</th><th>Keyboard</th></tr>
<tr><td>D-pad (and left stick)</td><td><kbd>↑</kbd> <kbd>↓</kbd> <kbd>←</kbd> <kbd>→</kbd></td></tr>
<tr><td>Cross</td><td><kbd>Z</kbd></td></tr>
<tr><td>Circle</td><td><kbd>X</kbd></td></tr>
<tr><td>Square</td><td><kbd>A</kbd></td></tr>
<tr><td>Triangle</td><td><kbd>S</kbd></td></tr>
<tr><td>L1 / R1</td><td><kbd>Q</kbd> / <kbd>W</kbd></td></tr>
<tr><td>L2 / R2</td><td><kbd>1</kbd> / <kbd>2</kbd></td></tr>
<tr><td>Start</td><td><kbd>Enter</kbd></td></tr>
<tr><td>Select</td><td><kbd>Tab</kbd></td></tr>
</table>

The US release confirms with **Cross** and cancels with **Circle**.

To change the keyboard layout, edit [`keys.ini`](keys.ini) at the repository root (one `button = key` per line).

<br>

## FAQ

<details>
<summary><b>Where do I get the game?</b></summary>
<br>

From your own disc. Nothing here downloads or ships it.
</details>

<details>
<summary><b>Why do I have to build it myself?</b></summary>
<br>

The recompiled code is a translation of the game's program, so it cannot be distributed. The repository only contains the code that makes that translation run.
</details>

<details>
<summary><b>Is it an emulator?</b></summary>
<br>

No. The game's code is compiled to native x64 ahead of time. The PS3 operating system and libraries the game calls are reimplemented as normal Windows code.
</details>

<details>
<summary><b>My PC shut down while the game was running.</b></summary>
<br>

`DivaF2nd.exe` and `run.cmd` run the game inside a job object limited to 50 % of the CPU (`PS3_CPU_CAP`) and 6 GB of memory (`PS3_MEM_CAP_MB`), at below-normal priority. This was added after a laptop powered off twice during development. Keep those limits unless you know your machine handles the load.
</details>

<details>
<summary><b>The game looks wrong. What do I send?</b></summary>
<br>

A screenshot, the screen you were on, and `run.log` / `run.err` from the repository root.

For an animation that looks wrong (for example too fast at 60 fps), press <kbd>F8</kbd> while it plays:
the time, the next 4 frames and a memory diff go to the `f8` folder. Send `f8/marks.txt` and the images.
</details>

<br>

## Credits

- Built on **[ps3recomp](https://github.com/sp00nznet/ps3recomp)** by Ned Heller (sp00nznet) and its contributors: the PPU/SPU lifters and the PS3 runtime. This project carries its local changes as [patches-ps3recomp.diff](patches-ps3recomp.diff).
- **[RPCS3](https://github.com/RPCS3/rpcs3)** is used to decrypt the game executable and the firmware, and its source was the reference for many system library behaviours.
- **[FFmpeg](https://ffmpeg.org)** decodes the game's movies (LGPL build, loaded at run time).
- **[SDL2](https://libsdl.org)** reads PlayStation and other non-XInput controllers (zlib license, loaded at run time).

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

<br>

## Legal

Independent fan project, not affiliated with or endorsed by SEGA, Crypton Future Media or Sony Interactive Entertainment.
You must supply your own legally obtained copy of the game. No game code, game data or firmware is distributed here.

The code in this repository is released under the MIT License (see [LICENSE](LICENSE)).
