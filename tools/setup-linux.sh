#!/usr/bin/env bash
# The Linux version from start to finish: what tools/Setup.ps1, tools/Get-Vulkan.ps1 and
# build.cmd do on Windows. Run it again after a failure or an update: done steps are skipped.
#   tools/setup-linux.sh <BLUS31431 ISO, or the extracted disc> [<disc key .dkey>]
#   Debian, Ubuntu: apt install git curl cmake ninja-build clang lld python3-venv p7zip-full pkg-config libsdl2-dev libpango1.0-dev libopengl0
#   Fedora:         dnf install git curl cmake ninja-build clang lld python3 p7zip p7zip-plugins pkgconf SDL2-devel pango-devel
#   Arch, SteamOS:  pacman -S git curl cmake ninja clang lld python 7zip pkgconf sdl2 pango
set -euo pipefail
game=${1:+$(realpath "$1")} key=${2:+$(realpath "$2")}
cd "$(dirname "$(realpath "$0")")/.."
root=$PWD usr=$PWD/game/PS3_GAME/USRDIR rpcs3=$PWD/ext/rpcs3-linux
export PYTHONUTF8=1 PYTHONPATH="$root/ext/ps3recomp/tools:$root/tools"
renice -n 10 $$ >/dev/null || true   # the PC stays usable

step() { printf '\n== %s\n' "$*"; }
fail() { echo "ERROR: $*" >&2; exit 1; }
# The pinned versions live in the Windows scripts only.
pin() { sed -n "s/^\$$1 *= *'\(.*\)'.*/\1/p" tools/Setup.ps1 | tr -d '\r'; }
fetch() {   # <url> <file> <sha256>
    [ -f "$2" ] || { echo "   downloading ${1##*/}"; mkdir -p "$(dirname "$2")"; curl -fL --retry 3 -C - -# -o "$2.part" "$1"; mv "$2.part" "$2"; }
    echo "$3  $2" | sha256sum -c --quiet || { rm "$2"; fail "${2##*/}: wrong SHA-256, run this again"; }
}
at_commit() {   # <url> <commit> <folder>
    [ "$(git -C "$3" rev-parse HEAD 2>/dev/null)" = "$2" ] && [ -e "$3/.git" ] && return
    mkdir -p "$3"; git -C "$3" init -q; git -C "$3" fetch -q --depth 1 "$1" "$2"; git -C "$3" checkout -q -f FETCH_HEAD
}
# A step writing a folder: <folder>.incomplete stays behind when it was cut short.
todo() { [ -e "$1.incomplete" ] || [ ! -e "$2" ] || return 1; mkdir -p "$(dirname "$1")"; touch "$1.incomplete"; rm -rf "$1"; }

step '1/9 Build tools'
z=$(command -v 7z || command -v 7zz || true)
for t in git curl cmake ninja clang clang++ ld.lld python3 pkg-config "${z:-7z}"; do
    command -v "$t" >/dev/null || fail "$t is missing: install the packages listed at the top of tools/setup-linux.sh"
done
pkg-config --exists sdl2 pangocairo || fail 'the SDL2 or Pango development files are missing: see the top of tools/setup-linux.sh'

step '2/9 ps3recomp (pinned commit + the port'"'"'s patch)'
sdk=ext/ps3recomp commit=$(pin Ps3recompCommit) patch=$root/patches-ps3recomp.diff
if ! git -C $sdk apply --reverse --check --ignore-whitespace "$patch" 2>/dev/null; then
    [ ! -e $sdk/.git ] || [ -z "$(git -C $sdk status --porcelain)" ] ||
        git -C $sdk -c user.name=setup -c user.email=setup@localhost stash push -q -u -m 'before an update of the port'
    at_commit "$(pin Ps3recompUrl)" "$commit" $sdk
    git -C $sdk apply --ignore-whitespace --whitespace=nowarn "$patch"
fi

step '3/9 Python tools'
py=$root/ext/venv/bin/python
[ -x "$py" ] || python3 -m venv ext/venv
"$py" -c 'import Crypto.Cipher.AES, capstone, construct, tabulate, tqdm' 2>/dev/null ||
    "$py" -m pip -q install pycryptodome==3.24.1 capstone==5.0.9 construct==2.10.70 tabulate==0.10.0 tqdm==4.70.1

step '4/9 Game files'
if [ -e game.incomplete ] || [ ! -f "$usr/EBOOT.BIN" ]; then
    [ -n "$game" ] || fail 'which game? tools/setup-linux.sh <your BLUS31431 ISO, or its extracted folder>'
    # game/ also holds the installed DLC and saves: only the disc's own files are replaced.
    touch game.incomplete; rm -rf game/PS3_GAME; mkdir -p game
    if [ -d "$game" ]; then
        [ -d "$game/PS3_GAME" ] || game=$(dirname "$game")
        [ -f "$game/PS3_GAME/USRDIR/EBOOT.BIN" ] || fail "no PS3_GAME/USRDIR/EBOOT.BIN in $game"
        cp -r "$game/." game/; chmod -R u+w game
    else
        if [ -n "$key" ]; then "$py" tools/decrypt_iso.py "$game" "$key" game.dec.iso; game=$root/game.dec.iso; fi
        "$z" x -y -ogame "$game" >/dev/null || true   # exit code 2 on every PS3 disc ("Headers Error"); checked just below
        rm -f game.dec.iso
    fi
    [ -f "$usr/EBOOT.BIN" ] || fail 'no PS3_GAME/USRDIR/EBOOT.BIN in that ISO'
    rm game.incomplete
fi
[ "$(head -c 3 "$usr/EBOOT.BIN")" = SCE ] || { rm -rf game/PS3_GAME; fail 'the disc is still encrypted: give its .dkey file as the second argument'; }
grep -aq BLUS31431 game/PS3_GAME/PARAM.SFO || echo '   warning: this is not BLUS31431, the only release the port supports'

step '5/9 Decrypt the game and the firmware library with RPCS3'
sre=$rpcs3/config/rpcs3/dev_flash/sys/external/libsre
run_rpcs3() { exec env XDG_CONFIG_HOME="$rpcs3/config" XDG_CACHE_HOME="$rpcs3/cache" "$rpcs3/squashfs-root/AppRun" "$@" >"$rpcs3/last.log" 2>&1; }   # in a subshell
decrypt() {   # <file> <result>
    (unset DISPLAY WAYLAND_DISPLAY; run_rpcs3 --decrypt "$1") || true   # no screen: no window
    [ -f "$2" ] || { tail -5 "$rpcs3/last.log"; fail "RPCS3 did not decrypt ${1##*/}"; }
}
if [ ! -f "$usr/EBOOT.elf" ] || [ ! -f "$sre.prx" ]; then
    # The same build as on Windows, with its settings in ext/: a RPCS3 of the player's is not touched.
    fetch https://github.com/RPCS3/rpcs3-binaries-linux/releases/download/build-26c0f450b42c28a9fe745fdfe8ff4246543a36c5/rpcs3-v0.0.44-20683-26c0f450_linux64.AppImage \
          "$rpcs3/rpcs3.AppImage" 25fab3765de1439149494921db6bf0bc228aff56ddb45ee89bdacd776fef1ce1
    [ -d "$rpcs3/squashfs-root" ] || (cd "$rpcs3"; chmod +x rpcs3.AppImage; ./rpcs3.AppImage --appimage-extract >/dev/null)
    mkdir -p "$rpcs3/config/rpcs3/GuiConfigs"
    printf '[main_window]\ninfoBoxEnabledWelcome=false\ninfoBoxEnabledInstallPUP=false\n' > "$rpcs3/config/rpcs3/GuiConfigs/CurrentSettings.ini"
fi
[ -f "$usr/EBOOT.elf" ] || decrypt "$usr/EBOOT.BIN" "$usr/EBOOT.elf"
if [ ! -f "$sre.prx" ]; then
    if [ ! -f "$sre.sprx" ]; then
        list=$(curl -fsSL "$(pin FwListUrl)"); [[ $list =~ CDN=(http[^\;]+/PS3UPDAT\.PUP) ]] || fail 'no PS3UPDAT.PUP link in the update list of Sony'
        [ -f ext/PS3UPDAT.PUP ] || { echo '   downloading the PS3 system update from Sony'; curl -fL --retry 3 -C - -# -o ext/PS3UPDAT.PUP.part "${BASH_REMATCH[1]}"; mv ext/PS3UPDAT.PUP.part ext/PS3UPDAT.PUP; }
        echo '   RPCS3 opens and asks "Install firmware?": answer Yes. It closes by itself.'
        run_rpcs3 --installfw "$root/ext/PS3UPDAT.PUP" & pid=$!
        until grep -aqs 'Successfully installed PS3 firmware' "$rpcs3/cache/rpcs3/RPCS3.log"; do
            kill -0 $pid 2>/dev/null || break
            sleep 2
        done
        { kill $pid; wait $pid; } 2>/dev/null || true
        [ -f "$sre.sprx" ] || { tail -5 "$rpcs3/last.log"; fail 'the firmware was not installed: run this again and answer Yes'; }
    fi
    decrypt "$sre.sprx" "$sre.prx"
fi

step '6/9 Translate the game to C++ (about 200 MB)'
t=ext/ps3recomp/tools
if todo port/recompiled port/recompiled/ppu_recomp.h; then
    mkdir -p analysis
    "$py" $t/ppu_loader.py "$usr/EBOOT.elf" -o analysis
    "$py" $t/find_functions.py "$usr/EBOOT.elf" --seed-json analysis/EBOOT.functions.json --output analysis/functions.json
    # 50k-line files: they spread over every core and each compiler stays small
    "$py" $t/ppu_lifter.py "$usr/EBOOT.elf" --functions analysis/functions.json --hle-stubs analysis/EBOOT.imports.json \
        --output port/recompiled --chunk-lines 50000
    rm port/recompiled.incomplete
fi
"$py" tools/patch_lift.py
if todo port/spu port/spu/spu_workloads.c; then
    SPU_ALLOW_DATA_WORDS=1 "$py" $t/build_spu_workloads.py --input "$usr/EBOOT.elf" --lifted port/spu --out port/spu/spu_workloads.c --constructor
    rm port/spu.incomplete
fi
if todo port/prx_libsre port/prx_libsre/libsre_image.c; then
    "$py" tools/gen_libsre.py "$sre.prx"
    rm port/prx_libsre.incomplete
fi
if todo shaders shaders; then
    "$py" tools/extract_shaders.py "$usr/rom/shader_ps3.farc" shaders
    rm shaders.incomplete
fi

step '7/9 FFmpeg (the movies)'
if todo ext/ffmpeg ext/ffmpeg/lib/libavcodec.so; then
    fetch https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-10-31-12-59/ffmpeg-n9.0.2-39-g7adfbe40dc-linux64-lgpl-shared-9.0.tar.xz \
          ext/dl/ffmpeg.tar.xz 5a58e2dffad4835ee3418939f2676d6898489f8e047299f5f62ee0da3f8dd5dc
    mkdir ext/ffmpeg; tar -xJf ext/dl/ffmpeg.tar.xz -C ext/ffmpeg --strip-components=1
    rm -r ext/dl ext/ffmpeg.incomplete
fi

# One job per GB of memory above the first 1.5, and a quarter of the cores left free.
cores=$(nproc) mb=$(awk '/^MemTotal/ { print int($2 / 1024) }' /proc/meminfo)
jobs=$((cores - (cores + 3) / 4)); max=$(((mb - 1536) / 1024)); [ $jobs -le $max ] || jobs=$max; [ $jobs -ge 1 ] || jobs=1
jobs=${BUILD_JOBS:-$jobs}

step '8/9 Vulkan headers and glslang (turns the shaders of the game into SPIR-V)'
vk=ext/vulkan
if todo $vk/glslang-install $vk/glslang-install/lib/cmake/glslang/glslang-config.cmake; then
    while read -r repo commit dir; do at_commit "https://github.com/KhronosGroup/$repo" "$commit" "$vk/$dir"; done < <(
        tr -d '\r' < tools/Get-Vulkan.ps1 | tr '\\' / | sed -n "s/^Get-Commit '\([^']*\)' *'\([0-9a-f]*\)' \"\$Vk\/\(.*\)\"/\1 \2 \3/p")
    cmake -S $vk/glslang -B $vk/glslang-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
        "-DCMAKE_INSTALL_PREFIX=$root/$vk/glslang-install" -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF -DENABLE_HLSL=ON -DENABLE_OPT=ON \
        -DGLSLANG_TESTS=OFF -DBUILD_EXTERNAL=ON -DSPIRV_SKIP_TESTS=ON -DSPIRV_SKIP_EXECUTABLES=ON "-DPython3_EXECUTABLE=$py" >/dev/null
    cmake --build $vk/glslang-build -j "$jobs"
    cmake --install $vk/glslang-build >/dev/null
    rm -r $vk/glslang-build $vk/glslang-install.incomplete
fi

step "9/9 Build the game ($jobs jobs)"
cmake -S port -B port/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    "-DPS3RECOMP_DIR=$root/ext/ps3recomp" "-DRECOMP_DIR=$root/port/recompiled" "-DPython3_EXECUTABLE=$py" -DPORT_SPU_INPUTS= \
    -DPS3RECOMP_FFMPEG_RUNTIME=ON "-DPS3RECOMP_FFMPEG_INCLUDE_DIR=$root/ext/ffmpeg/include" \
    -DPS3RECOMP_RSX_VULKAN=ON "-DPS3RECOMP_VULKAN_INCLUDE_DIR=$root/$vk/Vulkan-Headers/include" \
    "-Dglslang_DIR=$root/$vk/glslang-install/lib/cmake/glslang" "-DCMAKE_PREFIX_PATH=$root/$vk/glslang-install"
cmake --build port/build -j "$jobs" --target MyGameRecomp
cp -P ext/ffmpeg/lib/lib{avcodec,avutil,swresample}.so.* port/build/
ln -sf port/build/MyGameRecomp DivaF2nd
printf '\nReady: ./DivaF2nd starts the game.\n'
