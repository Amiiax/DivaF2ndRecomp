# Third-party notices

## ps3recomp

`patches-ps3recomp.diff` is a set of changes to ps3recomp
(https://github.com/sp00nznet/ps3recomp, commit e85647a3), and `port/` started from
its project template. ps3recomp is distributed under the MIT License:

> Copyright (c) 2026 Ned Heller / sp00nznet
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this
> software and associated documentation files (the "Software"), to deal in the Software
> without restriction, including without limitation the rights to use, copy, modify,
> merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
> permit persons to whom the Software is furnished to do so, subject to the following
> conditions:
>
> The above copyright notice and this permission notice shall be included in all copies
> or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.

## FFmpeg

Movies are decoded by FFmpeg (https://ffmpeg.org), licensed under the GNU LGPL 2.1 or
later. It is not part of this repository: the user supplies a shared build, which the
program loads at run time.

## SDL2

PlayStation and other non-XInput controllers are read through SDL2
(https://libsdl.org), licensed under the zlib license. It is not part of this repository:
tools/Setup.ps1 downloads the official release, which the program loads at run time. On
Linux it is the system's own, and tools/Make-Android.ps1 builds it into the app.

## glslang, SPIRV-Tools and the Vulkan headers

The Vulkan renderer (Linux, Android, optional on Windows) turns the game's shaders into
SPIR-V with glslang (https://github.com/KhronosGroup/glslang, BSD, MIT and Apache 2.0
licenses, see its LICENSE.txt) and SPIRV-Tools (https://github.com/KhronosGroup/SPIRV-Tools,
Apache 2.0). They are not part of this repository: tools/Get-Vulkan.ps1 downloads their
sources, which are built into the program.

## Cairo and Pango

On Linux, the F1 menu is drawn with the system's own Cairo (https://cairographics.org) and
Pango (https://pango.org), licensed under the GNU LGPL. None of their code is included here.

## RPCS3

RPCS3 (https://github.com/RPCS3/rpcs3, GPL-2.0) is used as an external tool to decrypt
the game executable and firmware modules. None of its code is included here.

## Age of Calamity Recomp and SPR Recomp

Frame generation follows the idea and the plan of these projects (eliasm4r / Elie-0066,
GPL-3.0-or-later), themselves after Inhale, Longshot and Hookshot. Their source was read;
none of their code is included here.

## Real-ESRGAN

The optional HD texture tool (tools/hd_textures.py) enlarges textures with
realesrgan-ncnn-vulkan (https://github.com/xinntao/Real-ESRGAN, release v0.2.5.0): the
program is MIT-licensed (https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan) and the
Real-ESRGAN models are under the BSD 3-Clause license. It is not part of this repository:
the tool downloads the official release into toolchain\ when it first runs.

## Kenney Input Prompts

The Xbox button icons (assets/button_icons_xbox.png, made by tools/make_button_icons.py)
are built from Kenney's "Input Prompts" 1.5 (https://kenney.nl/assets/input-prompts),
Creative Commons Zero (CC0). Thanks to Kenney (www.kenney.nl).

## M PLUS Rounded 1c

The translated sentences of the tutorials (lang/tutorial.bin, made by tools/make_tutorial.py)
are drawn with the font M PLUS Rounded 1c (https://fonts.google.com/specimen/M+PLUS+Rounded+1c),
SIL Open Font License 1.1. The font itself is not included.

## Noto Sans, Cascadia Mono

The Arabic, Hebrew, Thai and Hindi texts (lang/font.bin, lang/buttons.bin, lang/tutorial.bin,
made by tools/make_font.py, make_buttons.py and make_tutorial.py) are drawn with Noto Sans
Arabic, Hebrew, Thai and Devanagari (https://fonts.google.com/noto) and Cascadia Mono
(https://github.com/microsoft/cascadia-code), SIL Open Font License 1.1. The fonts themselves
are not included.

## DirectXTex (texconv)

The same tool converts textures with texconv from DirectXTex
(https://github.com/microsoft/DirectXTex), MIT License, Copyright (c) Microsoft
Corporation. It is downloaded the same way and not included here.
