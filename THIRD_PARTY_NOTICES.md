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
tools/Setup.ps1 downloads the official release, which the program loads at run time.

## RPCS3

RPCS3 (https://github.com/RPCS3/rpcs3, GPL-2.0) is used as an external tool to decrypt
the game executable and firmware modules. None of its code is included here.
