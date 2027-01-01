<div align="center">

<img src="assets/icon.png" width="140" alt="DivaF2ndRecomp icon">

# DivaF2ndRecomp

### Hatsune Miku: Project DIVA F 2nd, running natively on Windows

A static recompilation of the PlayStation 3 game: its PowerPC code is translated to C ahead of time<br>
and compiled into a native Windows program, with the PS3 system libraries reimplemented on top of Direct3D 12.

[![Release](https://img.shields.io/github/v/release/Amiiax/DivaF2ndRecomp?include_prereleases&style=for-the-badge&label=release)](https://github.com/Amiiax/DivaF2ndRecomp/releases)
[![Downloads](https://img.shields.io/github/downloads/Amiiax/DivaF2ndRecomp/total?style=for-the-badge&color=39c5bb)](https://github.com/Amiiax/DivaF2ndRecomp/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64-blue?style=for-the-badge)](#requirements)
[![License](https://img.shields.io/badge/license-MIT-brown?style=for-the-badge)](LICENSE)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**[Status](#status) · [Building](#building) · [RecompLauncher](#recomplauncher) · [Playing](#playing) · [Options menu](#options-menu-f1) · [Controls](#controls) · [FAQ](#faq) · [Legal](#legal)**

</div>

> [!IMPORTANT]
> **No game files are included.** You need your own dump of the US disc, **BLUS-31431**.
> The repository holds the port's own code and patches only: nothing generated from the game or from Sony's firmware.

> [!NOTE]
> **Playable, still in progress.** The game boots, plays songs from start to finish at 60 fps and saves.
> There is no ready-made build: it is built on your PC from your own copy of the game, by hand or by [RecompLauncher](#recomplauncher).

<br>

## Status

- **Native code**: about 20,600 PPU functions recompiled to C. The game's two small SPU programs still run in ps3recomp's SPU interpreter.
- **Direct3D 12 renderer**: RSX command stream, vertex and fragment programs translated to HLSL at run time, with a disk cache of compiled shaders (`shadercache/`). Every shader of the game is compiled into it at setup (or on the first start), so songs do not freeze the first time they meet one.
- **Playable**: title screen, save creation, Home menu, song select, rhythm game with notes and HUD, result screen.
- **Audio**: music and sound effects through WASAPI.
- **Movies**: H.264 decoding through FFmpeg (LGPL, loaded at run time).
- **Input**: Xbox (XInput) and PlayStation controllers (DualShock 4, DualSense, through SDL2), keyboard.
- **Display**: rendered at 1080p by default (720p to 4K), windowed (several sizes) or borderless fullscreen, VSync, FPS counter, all from the in-game [options menu](#options-menu-f1).
- **Languages**: the game's menus in 30 languages (F1 menu): English, French, Spanish, German, Italian, Portuguese, Dutch, Russian, Japanese, Chinese (Traditional, Simplified), Polish, Swedish, Danish, Norwegian, Finnish, Catalan, Indonesian, Czech, Hungarian, Romanian, Turkish, Ukrainian, Greek, Vietnamese, Korean, Arabic, Hebrew, Thai and Hindi. Corrections from native speakers are welcome: one text file per language in `lang/`.
- **Extras**: your own [DLC](#dlc), [mods](#mods), optional [HD textures](#hd-textures), <kbd>F12</kbd> screenshots, automatic save backups.

| Area | State |
| --- | --- |
| Boot, menus, saves | Works |
| Rhythm game | Works |
| 60 fps | On by default, holds 60 fps on the tested songs. 30 fps (the original rate) in the options menu |
| Lighting, stages, PV backgrounds | Work |
| 3D characters | Work |
| Opening movie, PV movies | Play (no dropped pictures) |
| End credits | Same length as at 30 fps, scrolling at 60 fps |
| Home menu, effects | Work (cube icons, rings, glitter particles) |
| Options menu (F1) | Works: controller, keyboard and mouse; the game keeps running |

### Known limitations

- Online features (PSN) are not available: the services are gone. Edits are shared [as files](#sharing-edits) instead.
- At 60 fps a few short effects may still run faster than at 30 fps; press <kbd>F8</kbd> when you see one (see the FAQ).
- Frame generation (off by default) can blur the edges of very fast moves, and shows the game about one frame later (see the FAQ).

<br>

## Building

The build turns **your** copy of the game into source code on your machine, then compiles it.

### With the setup (easiest)

1. Download the latest release zip from [Releases](https://github.com/Amiiax/DivaF2ndRecomp/releases) and extract it
   to a short path, such as `C:\DivaF2ndRecomp`.
2. Start **`DivaF2nd Setup.exe`**.
3. Pick your BLUS-31431 disc image (or its extracted folder), and its `.dkey` if the image is encrypted. Each file
   is checked as you pick it. If you own DLC, also pick the folder holding their `.pkg` files (optional).
4. Press **Install**. The setup downloads its own build tools into the folder (nothing is installed on
   Windows, no admin prompt), prepares the game and compiles it; the
   steps and a progress bar show where it is. When it is done, press **Play** (a desktop shortcut is made too).

If it stops, press **Install** again: it picks up where it stopped. **Report a problem...** makes a zip with the
logs to attach to an issue.

> **Windows says it "protected your PC"?** The setup is not signed: click *More info*, then *Run anyway*.

### Updating

1. Close the game, then extract the new release zip **over the old folder** (replace the files).
2. Start the game (`DivaF2nd.exe`), or `DivaF2nd Setup.exe`, and press **Update**: it builds the new version from the game files it already has, so
   the disc image is not needed again.

Your saves, settings, DLC, mods, Edits and photos stay. In a terminal: run `tools\Setup.ps1` (without `-Iso`), then `build.cmd`.

### In a terminal

In PowerShell, from the repository root:

```bat
powershell -ExecutionPolicy Bypass -File tools\Setup.ps1 -Iso <your BLUS-31431 dump>
build.cmd
```

`tools\Setup.ps1` downloads its build tools into `toolchain\` and extracts your disc. It downloads
RPCS3 (used as a decryption tool only) and Sony's official PS3 system update, then generates
the port's sources from your game and firmware. Each finished step is skipped, so you can
rerun it after a failure. [docs/BUILDING.md](docs/BUILDING.md) explains each step.

### Requirements

- **System**: Windows 10 or 11, 64-bit.
- **Graphics**: a Direct3D 12 GPU.
- **Memory**: 8 GB is enough. The build runs as many compile jobs as the memory and the CPU allow (about 3 minutes
  and 3.3 GB on a 16-thread CPU); `BUILD_JOBS` overrides it.
- **Tools**: none to install. The setup downloads its own (LLVM-MinGW clang, CMake, Ninja, Git, 7-Zip, Python)
  into the folder, about 300 MB; no Visual Studio, no admin rights. Delete `toolchain\` to remove them.
- **Disk space**: 15 GB free for the first setup (the extracted game, the copy it installs at its first start, the tools and the build), 5 GB more for an encrypted disc image. Not on a FAT32 disk or a network folder.
- **Game**: a dump of BLUS-31431 (`.iso`), or its extracted folder (the one holding `PS3_GAME`).
  An encrypted `.iso` (a Redump dump, for one) also needs its disc key: add `-Key <the .dkey file>`.

<br>

## RecompLauncher

The release zip carries a `recomplauncher.json`, so [RecompLauncher](https://recomplauncher.com) can set the
game up: pick your BLUS-31431 copy (and its `.dkey` if the image is encrypted), tick the build tools, and its setup step (`DivaF2nd.exe --prepare`,
which runs `tools\Prepare.ps1`) does the same as `tools\Setup.ps1` and `build.cmd`, then Play starts the game.
The settings of the options menu and the keyboard layout are on the game's page.

- **Windows only.** The setup step uses Windows build tools; it was not tried through Proton.
- Under RecompLauncher, settings, keys, saves, the shader cache and `logs\run.log` go in the launcher's
  data folder (`recompdata`) instead of the repository root. Run by hand, nothing changes.
- The first setup takes about 10 minutes (downloads, then a 3-minute build on a recent CPU) and about 13 GB of disk. A new release builds again, reusing the game files
  and the lifted code, so your copy is not asked for again.

<br>

## Steam Deck and Linux

**On Linux**, a native version is being made. It was only run in a virtual machine so far, never on a real graphics card. Install the packages listed at the top of `tools/setup-linux.sh`, then:

```sh
tools/setup-linux.sh <your BLUS31431 ISO> [<disc key .dkey>]
./DivaF2nd
```

[docs/BUILDING.md](docs/BUILDING.md#linux-experimental) has the details.

**On Android**, a version is being made too, with a pad drawn on the touch screen. It was only run on a virtual phone so far. You make the app yourself, from the game built on your PC: see [docs/BUILDING.md](docs/BUILDING.md#android-experimental).

**On a Steam Deck**, build the game on a Windows PC, then make a folder for the Deck, to run through Proton:

```
powershell -ExecutionPolicy Bypass -File tools\Make-SteamDeck.ps1
```

It writes `out\DivaF2nd-SteamDeck` (add `-Saves` to take your saves along): copy it to the Deck and follow the `README-SteamDeck.txt` inside. The folder holds your own game files: do not share it.

With `-Native` it makes the Linux version instead (`out\DivaF2nd-Linux`), which needs no Proton: it builds it first, about 20 minutes the first time.

**This has not been tried on a real Steam Deck yet.** If you try it, please open an issue with what happened and the `run.log` and `run.err` files.

<br>

## Playing

<img src="assets/icon.png" width="48" align="left" alt="DivaF2nd.exe icon">

Double-click **`DivaF2nd.exe`** at the repository root (`build.cmd` puts it there). It starts the
game straight away with the right settings and no console window, and writes the game's output to
`run.log` / `run.err`. `run.cmd` does the same from a terminal, with the output on screen.
<br clear="left">

The settings are kept in `settings.ini` and the keyboard layout in `keys.ini`, both at the repository root.
Change them from the options menu rather than by hand.

Saves are in `gamedata\dev_hdd0\home\00000001\savedata`. Each start, if they changed, a copy goes to
`gamedata\backups\savedata_<date>_<time>` first (the 5 newest are kept; `DIVA_SAVE_BACKUPS=<n>` changes that,
`0` turns it off). To go back to one: <kbd>F1</kbd> > Game > Restore a save backup, then restart the game.

<br>

## Options menu (F1)

Press <kbd>F1</kbd> in the game, or **Select** on a controller (in Edit Mode, **Select + Start**): the menu slides in from the right, in the style of the song selection,
and the game keeps running (so volume changes are heard at once). It works with a controller (d-pad or left stick, **Cross** to
change, **Circle** to close, **L1 / R1** for the tabs), the keyboard (arrows, <kbd>Enter</kbd>,
<kbd>Esc</kbd>, <kbd>PgUp</kbd> / <kbd>PgDn</kbd>) or the mouse. Changes apply at once and are saved, except the
ones marked **RESTART**, which apply the next time the game starts.

| Tab | Settings |
| --- | --- |
| △ Display | Display mode (windowed / fullscreen), window size, render resolution (720p to 4K), VSync (Off / On / Smooth), FPS counter, texture filtering (up to 16x anisotropic), HD textures (coming soon), button icons (Auto / PlayStation / Xbox: Xbox icons on the notes, the prompts and the texts), aspect ratio (16:9 or stretch) |
| ○ Game | Language (30 of them, RESTART. The menus, help pages, dialogs, Edit Mode, DIVA Room, tutorial blackboard, buttons, screen titles and most names of modules, items and skins are translated; the grades, the labels of the result screen and the pictures of the help pages stay in English. This menu follows the language too. Songs, lyrics and character names stay as they are), frame rate (60 fps / 30 fps), frame generation (off, or up to your screen's refresh rate; see the FAQ), pause in background, skip the start-up logos (RESTART), music video opacity (darkens the video behind the notes while you play, not when you watch it), live audience (always cheers, or only while you move the right stick as in the original), your birthday (celebrated in the DIVA Room), unlock everything (songs, modules, items, skins, DIVA Room, Art Gallery; load your save first, press twice; your saves are copied to `gamedata\backups\before_unlock_...` before), open the screenshots, photos or save backups folder, restore a save backup (RESTART; the saves it replaces are kept in `gamedata\backups\before_restore_...`) |
| × Audio | Master volume, mute when the window is in the background |
| □ Controls | Keyboard key of each PS3 button (press Cross, then the new key), reset to defaults |
| ◇ Mods | Each mod on or off (RESTART), open the `mods` folder |

<br>

## Mods

Put each mod in its own folder under **`mods\`** at the repository root (next to `settings.ini`),
laid out like the game's `rom` folder. Mods load in name order, and a later one wins over an earlier
one for the same file. A folder whose name starts with `_` is turned off.

- Files at the top of a mod (`mods\MyMod\aet_adv_cmn.farc`, `pv_001.dsc`...) replace the files of the
  same name inside `rom\data.psarc`, where nearly all the game's data lives, or are added to it.
  They are laid over the archive as the game reads it: no copy is made, and a change costs no wait.
- Files in sub-folders replace the loose files at the same place under `rom\`
  (`mods\MyMod\sound\bgm\opening.ogg`, `mods\MyMod\movie\...`).
- A mod that holds the `rom` folder itself (`mods\MyMod\rom\...`), or that was unpacked into one folder
  too many (`mods\MyMod\MyMod\...`), works too.

The game files are never changed: delete or rename the mod folder to go back.
Set `DIVA_MODS=0` to start without mods.

<br>

## DLC

The DLC you bought for the PS3 version (songs, modules, skins: content ids `UP0177-NPUB31488_00-...`) work too.
In the setup, pick the folder holding their `.pkg` files (sub-folders are searched) and press **Install**; on a
game that is already built only the DLC are installed. In a terminal: `tools\Install-Dlc.ps1 -Dlc <folder>`.

**To add DLC later, without the setup**: put the `.pkg` files in the `dlc` folder next to `DivaF2nd.exe`
(<kbd>F1</kbd> > Mods > **Open the DLC folder**) and start the game with `DivaF2nd.exe`. They are installed before
it starts, then moved to `dlc\_installed` (or `dlc\_failed`: `dlc\install.log` says why).

They are installed with RPCS3 (already used by the setup) into `game\game\NPUB31488`, where the game finds them
on its next start. The `.rap` license files are not needed.

<br>

## Your own music in Edit Mode

Create a `music` folder next to `DivaF2nd.exe` and put your `.mp3` files in it (sub-folders work too). They are listed
in Edit Mode, in the **MP3** tab of the song list, under their file name.
<kbd>F1</kbd> > Mods > **Open the music folder** opens that folder, and creates it if there is none.

When the game asks for a text (the name of a playlist, the title of an Edit, its comments...), type it on the keyboard,
or pick the letters with the controller: **Start** or <kbd>Enter</kbd> confirms, **Circle** or <kbd>Esc</kbd> cancels.

In Edit Mode, Select on the controller is the game's own help: open the port's menu with **Select + Start**, or <kbd>F1</kbd> on the keyboard.

## Your photos

Photos taken in the Photo Studio or a live show go in the `photos` folder next to `DivaF2nd.exe`
(<kbd>F1</kbd> > Game > **Open the photos folder**). A JPG or PNG file you put there (256x256 or more; a large one is reduced)
can be the Photo Studio's background: Image Setup > XMB photos ("My images" in the translated menus).

## Sharing Edits

The `edits` folder next to `DivaF2nd.exe` holds the Edits to share, as `.divaedit` files
(<kbd>F1</kbd> > Mods > **Open the Edits folder**).

- **Get one**: put the `.divaedit` file in `edits`, then choose "Load data" in Edit Mode. No restart is needed. The Edit goes
  in a free slot, never over one of yours, and the file moves to `edits\_installed` (`edits\_failed` if it is damaged).
- **Give yours**: each time you save an Edit, a copy is put in `edits\my edits`. Send that file.
- The music is not in the file. For an Edit made on an MP3, the other player needs the same `.mp3` in their `music` folder.

<br>

## HD textures

HD textures are coming in a later version: both lines of the Display tab show **SOON** and none are
used for now, even if you made some before. They are 2x copies of the game's textures, made from your own
game files (`PS3_HD_TEXTURES=<folder>` still loads them, for testing). The copies are
made on your graphics card with Real-ESRGAN and stored in **`hd_textures\`** (about 2 GB for all of
them); the first run downloads Real-ESRGAN and texconv into `toolchain\`. It takes a while, runs at
low priority and pauses now and then, so the PC stays usable.
From a terminal: `ext\python\python.exe tools\hd_textures.py --what ui` (menus and interface only) or `--what all`.

<br>

## Controls

With several controllers, or a controller and the keyboard, the one in use plays. Xbox pads work through XInput, PlayStation pads (DualShock 4, DualSense,
USB or Bluetooth) and other controllers through SDL2. On a PlayStation pad, Options is Start and Share or the
touchpad click is Select. `PAD_SDL=0` turns SDL2 off. The keyboard works when the game window has focus.

<table>
<tr><th>PS3 button</th><th>Keyboard (default)</th></tr>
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

The US release confirms with **Cross** and cancels with **Circle**. The keys can be changed in the
options menu (Controls tab).

<table>
<tr><th>Key</th><th>Action</th></tr>
<tr><td><kbd>F1</kbd></td><td>Options menu</td></tr>
<tr><td><kbd>F11</kbd> or <kbd>Alt</kbd>+<kbd>Enter</kbd></td><td>Windowed / fullscreen (kept for the next start)</td></tr>
<tr><td><kbd>F8</kbd></td><td>Mark an animation that looks wrong (see the FAQ)</td></tr>
<tr><td><kbd>F12</kbd></td><td>Screenshot (PNG in the <code>screenshots</code> folder)</td></tr>
<tr><td><kbd>Esc</kbd></td><td>Closes the options menu (it does not quit the game: use the window's close button or <kbd>Alt</kbd>+<kbd>F4</kbd>)</td></tr>
</table>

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
<summary><b>Fullscreen or 1920x1080 does not look sharper.</b></summary>
<br>

The image is drawn at the **Render resolution** of the options menu (Display tab, 1080p by default, up to 4K;
applies at once), then scaled to the window. A window that does not fit the screen with its title bar
is made smaller by Windows, which blurs it a little: use fullscreen or a smaller window size. Menu text keeps the
sharpness of the game's own textures, made for 720p.
</details>

<details>
<summary><b>Can it run above 60 fps?</b></summary>
<br>

The game itself runs at 60 fps at most, but it can look smoother on a faster screen: turn on **Frame generation**
(options menu, Game tab); it applies at once. Pictures are made between the game's own, one for each refresh of your
screen (**Auto**), or 120, 144 or 240 a second where the screen goes higher. Songs, characters and menus keep their speed.

- What you see comes about one frame later than without it (around 25 ms on a 100 Hz screen). If your timing feels off, redo the game's calibration, or turn it off.
- The edges of very fast moves can be a little blurred, and lights that flash are blended.
- It asks more of the graphics card. When the card cannot keep up, fewer pictures are made.
- On a 60 Hz screen at 60 fps there is nothing to add. The Android version does not have it.
- It has its own timing, so the VSync setting does nothing while it is on.
</details>

<details>
<summary><b>How do I go back to the default settings?</b></summary>
<br>

Delete `settings.ini` at the repository root (and `keys.ini` for the keyboard layout, or use "Reset to defaults" in the Controls tab).
</details>

<details>
<summary><b>My PC shut down while the game was running.</b></summary>
<br>

`DivaF2nd.exe` and `run.cmd` run the game inside a job object limited to 50 % of the CPU (`PS3_CPU_CAP`; at least 4 threads, so no limit on a PC with 4 or fewer) and 6 GB of memory (`PS3_MEM_CAP_MB`), at below-normal priority. This was added after a laptop powered off twice during development. Keep those limits unless you know your machine handles the load.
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
- **[RPCS3](https://github.com/RPCS3/rpcs3)** is used to decrypt the game executable and the firmware, and its source was the reference for many system library behaviours. The 60 fps patch follows the RPCS3 patch by Brolijah.
- Frame generation follows the idea and the plan of Age of Calamity Recomp and SPR Recomp (eliasm4r / Elie-0066), themselves after Inhale, Longshot and Hookshot. Its code and shaders were written for this project.
- **[FFmpeg](https://ffmpeg.org)** decodes the game's movies (LGPL build, loaded at run time).
- **[SDL2](https://libsdl.org)** reads PlayStation and other non-XInput controllers (zlib license, loaded at run time).

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

<br>

## Legal

Independent fan project, not affiliated with or endorsed by SEGA, Crypton Future Media or Sony Interactive Entertainment.
You must supply your own legally obtained copy of the game. No game code, game data or firmware is distributed here.

The code in this repository is released under the MIT License (see [LICENSE](LICENSE)).
