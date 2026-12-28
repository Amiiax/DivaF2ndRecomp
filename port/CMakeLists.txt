cmake_minimum_required(VERSION 3.20)
project(MyGameRecomp
    VERSION 0.1.0
    LANGUAGES C CXX
    DESCRIPTION "Recompiled PS3 game project (ps3recomp)"
)

# ---------------------------------------------------------------------------
# Standards
# ---------------------------------------------------------------------------
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Prefer Ninja if available
if(NOT CMAKE_GENERATOR MATCHES "Ninja" AND NOT DEFINED ENV{CMAKE_GENERATOR})
    message(STATUS "Tip: use -G Ninja for faster builds")
endif()

# ---------------------------------------------------------------------------
# The two directories this project is built from
# ---------------------------------------------------------------------------
# PS3RECOMP_DIR is the toolkit checkout: include/, runtime/, libs/, tools/.
# RECOMP_DIR is where the lifter's output for THIS game lives. They are
# separate on purpose -- a port keeps its generated code in its own tree and
# points at whatever toolkit checkout it is building against:
#
#   cmake -B build -G Ninja \
#         -DPS3RECOMP_DIR=/path/to/ps3recomp \
#         -DRECOMP_DIR=/path/to/my_game/recompiled
#
if(NOT DEFINED PS3RECOMP_DIR)
    # Default: this project is still sitting inside ps3recomp/templates/project/
    get_filename_component(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../" ABSOLUTE)
endif()
get_filename_component(PS3RECOMP_DIR "${PS3RECOMP_DIR}" ABSOLUTE)

set(RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/recompiled" CACHE PATH
    "Directory holding the lifter's output: ppu_recomp.h and the lifted sources")
get_filename_component(RECOMP_DIR "${RECOMP_DIR}" ABSOLUTE)

message(STATUS "ps3recomp SDK:   ${PS3RECOMP_DIR}")
message(STATUS "Lifted output:   ${RECOMP_DIR}")

if(NOT EXISTS "${RECOMP_DIR}/ppu_recomp.h")
    message(FATAL_ERROR
        "No ppu_recomp.h in ${RECOMP_DIR}.\n"
        "That header and the lifted sources beside it are what "
        "tools/ppu_lifter.py writes. Run the lifter, drop its output there, "
        "or point -DRECOMP_DIR= at wherever it already is.")
endif()

# The lifted translation units. A game's lift is hundreds of generated files,
# so they are globbed rather than listed; re-run CMake after a fresh lift.
file(GLOB RECOMP_SOURCES CONFIGURE_DEPENDS
    "${RECOMP_DIR}/*.c"
    "${RECOMP_DIR}/*.cpp"
)
if(NOT RECOMP_SOURCES)
    message(FATAL_ERROR
        "${RECOMP_DIR} has a ppu_recomp.h but no .c or .cpp beside it. The "
        "lifted functions and the function table live in those; without them "
        "there is nothing to run.")
endif()
list(LENGTH RECOMP_SOURCES RECOMP_SOURCE_COUNT)
message(STATUS "Lifted sources:  ${RECOMP_SOURCE_COUNT} file(s)")

# ---------------------------------------------------------------------------
# ps3recomp runtime library
# ---------------------------------------------------------------------------
# Built from source as a subdirectory rather than imported as a prebuilt
# archive. A static library carries none of its own link requirements, so an
# imported one arrives without SDL2, pthreads, the Metal frameworks or the
# Winsock/XInput imports -- the link then fails on every platform for a
# different reason. add_subdirectory hands all of that over with the target.
if(MINGW)
    # LLVM-MinGW (build.cmd). Windows 10 APIs (GetCurrentThreadStackLimits...):
    # MinGW's default target is older. CodeView line tables, written to a PDB at
    # link time, so the crash handler (dbghelp) still names functions and lines.
    # Set here so the runtime subdirectory gets them too.
    add_compile_definitions(_WIN32_WINNT=0x0A00)
    add_compile_options(-gcodeview -gline-tables-only)
endif()
add_subdirectory("${PS3RECOMP_DIR}" "${CMAKE_BINARY_DIR}/ps3recomp_sdk"
                 EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# The HLE NID table
# ---------------------------------------------------------------------------
# Maps each firmware import NID onto the handler in the runtime that answers
# it. A port may keep a hand-curated one beside its lift; otherwise generate
# the canonical every-module table, which is what the toolkit's own boot
# harness uses.
if(EXISTS "${RECOMP_DIR}/ppu_hle_nids.cpp")
    set(HLE_NID_TABLE "${RECOMP_DIR}/ppu_hle_nids.cpp")
    message(STATUS "HLE NID table:   ${HLE_NID_TABLE}")
else()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(HLE_NID_TABLE "${CMAKE_CURRENT_BINARY_DIR}/ppu_hle_nids.cpp")
    # The generator discovers handlers from library definitions. Rebuild when
    # an existing module changes, and reconfigure when a new module is added.
    file(GLOB_RECURSE HLE_NID_SOURCES CONFIGURE_DEPENDS
        "${PS3RECOMP_DIR}/libs/*.c")
    # A removed input cannot make the output older than a remaining dependency.
    # Track the list itself so deletions also remove stale handler references.
    set(HLE_NID_SOURCE_LIST "${CMAKE_CURRENT_BINARY_DIR}/hle_nid_sources.txt")
    file(GENERATE OUTPUT "${HLE_NID_SOURCE_LIST}" CONTENT "${HLE_NID_SOURCES}\n")
    add_custom_command(
        OUTPUT "${HLE_NID_TABLE}"
        COMMAND "${Python3_EXECUTABLE}"
                "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                --out "${HLE_NID_TABLE}" --all
        DEPENDS "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                "${PS3RECOMP_DIR}/tools/nid_database.py"
                ${HLE_NID_SOURCES} "${HLE_NID_SOURCE_LIST}"
        COMMENT "Generating the HLE NID -> handler table")
    message(STATUS "HLE NID table:   generated (every module)")
endif()

# ---------------------------------------------------------------------------
# The game executable
# ---------------------------------------------------------------------------
# The PPU boot scaffold is compiled here rather than taken from the runtime
# library: every one of these files #includes the lifter's per-game
# ppu_recomp.h, so they can only be built against a particular lift.
set(PS3RECOMP_SCAFFOLD
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_hle.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_fs.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_sysprx.cpp"
)

# ---------------------------------------------------------------------------
# Lifted SPU images (optional)
# ---------------------------------------------------------------------------
# A title that runs SPU work gets its images lifted into <SPU_DIR>/<image>/ by
# tools/spu_lifter.py, with a registration TU generated by
# tools/build_spu_workloads.py. cellSpurs dispatches them by content
# fingerprint, so the generated table is keyed to the images THIS build ships:
# a table generated from another release registers signatures that can never
# match, which is worse than shipping none. Both the table and the job-module
# registry self-register from constructors and are therefore optional -- a tree
# that has not lifted its SPU images yet configures and links without them.
set(SPU_DIR "${CMAKE_CURRENT_SOURCE_DIR}/spu" CACHE PATH
    "Directory holding the lifted SPU images (<SPU_DIR>/<image>/spu_recomp.c)")
option(PORT_ENABLE_SPU "Compile and register the title's lifted SPU images" ON)

set(PORT_SPU_INPUTS "" CACHE STRING
    "Input files to scan for all embedded SPU ELF programs (semicolon-separated decrypted ELF/PRX/data paths)")
set(SPU_SOURCES "")
if(PORT_ENABLE_SPU AND PORT_SPU_INPUTS)
    include("${PS3RECOMP_DIR}/cmake/PS3RecompSPU.cmake")
    ps3recomp_generate_spu("${CMAKE_CURRENT_BINARY_DIR}/generated_spu" ${PORT_SPU_INPUTS})
    list(APPEND SPU_SOURCES ${SPU_GENERATED_SOURCES}
         "${PS3RECOMP_DIR}/runtime/spu/spu_dispatch_mt.c")
elseif(PORT_ENABLE_SPU)
    file(GLOB SPU_LIFTED CONFIGURE_DEPENDS "${SPU_DIR}/*/spu_recomp.c")
    if(SPU_LIFTED)
        list(LENGTH SPU_LIFTED SPU_IMAGE_COUNT)
        message(STATUS "Lifted SPU:      ${SPU_IMAGE_COUNT} image(s)")
        # The musttail indirect-branch fast path. Excluded from the runtime
        # library on purpose (see the SDK root CMakeLists): it must be built
        # here, by clang, or the tail call degrades to a plain call and a guest
        # loop that branches indirectly walks the thread stack off its guard
        # page a few thousand iterations in.
        list(APPEND SPU_SOURCES ${SPU_LIFTED}
             "${PS3RECOMP_DIR}/runtime/spu/spu_dispatch_mt.c")
        # Generated beside the lift; each is present only once its generator
        # has been run, so each is included only if it is actually here.
        foreach(gen IN ITEMS spu_workloads.c jobmods_register.c taskset_policy_bytes.c)
            if(EXISTS "${SPU_DIR}/${gen}")
                list(APPEND SPU_SOURCES "${SPU_DIR}/${gen}")
            else()
                message(STATUS "  (no ${gen} -- not registered)")
            endif()
        endforeach()
    else()
        message(STATUS "Lifted SPU:      none found in ${SPU_DIR}")
    endif()
endif()

# Lifted libsre (generated locally from the user's firmware by tools/, never
# committed). When present, the SPURS LFQueue NIDs run on the real libsre.
set(DIVA_LIBSRE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/prx_libsre")
set(DIVA_LIBSRE_SOURCES "")
if(EXISTS "${DIVA_LIBSRE_DIR}/libsre_recomp.h" AND EXISTS "${DIVA_LIBSRE_DIR}/libsre_image.c")
    file(GLOB DIVA_LIBSRE_LIFTED CONFIGURE_DEPENDS "${DIVA_LIBSRE_DIR}/libsre_recomp_*.cpp")
    set(DIVA_LIBSRE_SOURCES
        prx_libsre_load.cpp
        "${DIVA_LIBSRE_DIR}/libsre_image.c"
        "${PS3RECOMP_DIR}/runtime/prx/prx_loader.c"
        ${DIVA_LIBSRE_LIFTED})
    message(STATUS "Lifted libsre:   ${DIVA_LIBSRE_DIR}")
else()
    message(STATUS "Lifted libsre:   none (SPURS LFQueue stays HLE)")
endif()

# On Android an activity loads the game: a library, not a program.
if(ANDROID)
    add_library(${PROJECT_NAME} SHARED)
else()
    add_executable(${PROJECT_NAME})
endif()
target_sources(${PROJECT_NAME} PRIVATE
    main.cpp
    stubs.cpp
    port_extension.cpp
    game_hooks.cpp
    mods.cpp
    save_backup.cpp
    unlock_all.cpp
    edit_share.cpp
    photo.cpp
    diag.cpp
    os.cpp
    settings.cpp
    launcher/options.c
    ${PS3RECOMP_SCAFFOLD}
    ${HLE_NID_TABLE}
    ${RECOMP_SOURCES}
    ${SPU_SOURCES}
    ${DIVA_LIBSRE_SOURCES}
)
if(DIVA_LIBSRE_SOURCES)
    target_compile_definitions(${PROJECT_NAME} PRIVATE DIVA_LIBSRE=1)
endif()

# The lifted SPU sources use bare #include "spu_context.h". Scope that include
# directory (and their flags) to those TUs alone: adding it to the whole target
# changes the compile command of every lifted PPU TU, and those are large enough
# that the needless rebuild is measured in tens of minutes.
#   SPU_USE_DISPATCH_MT -- route SPU_IB_DISPATCH through the musttail path.
#   -O2                 -- the target-wide -O1 exists for the huge PPU TUs; the
#                          SPU sources are small and decode-hot, so they get
#                          full optimization. The last -O on the line wins.
if(SPU_SOURCES)
    set_source_files_properties(${SPU_SOURCES} PROPERTIES
        INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/spu"
        COMPILE_DEFINITIONS SPU_USE_DISPATCH_MT)
    if(NOT MSVC OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2")
    endif()
endif()

# app.rc carries the icon and the version block, game.rc the manifest; they need a
# resource compiler. Listing it as a source on a host that has none is not a
# link error, it is a "no rule to make" for a file nothing can consume.
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app.rc")
    target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/app.rc" "${CMAKE_CURRENT_SOURCE_DIR}/game.rc")
endif()
# F1 options menu drawn over the game window (options_menu.cpp). It is also
# where the player types (cellOskDialog).
target_sources(${PROJECT_NAME} PRIVATE options_menu.cpp)
target_compile_definitions(ps3recomp_runtime PRIVATE PS3RECOMP_NATIVE_OSK_PORT=1)
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE imm32)
    target_link_libraries(${PROJECT_NAME} PRIVATE gdiplus)
elseif(ANDROID)
    target_sources(${PROJECT_NAME} PRIVATE os_posix.cpp)     # the menu is drawn by android/java/org/divaf2nd/Draw.java
    find_package(SDL2 REQUIRED CONFIG)
    target_link_libraries(${PROJECT_NAME} PRIVATE SDL2::SDL2)
else()
    target_sources(${PROJECT_NAME} PRIVATE os_posix.cpp)
    # What the menu is drawn with; no pkg-config, so that a cross build finds them too.
    foreach(_h cairo.h:cairo pango/pangocairo.h:pango-1.0 glib.h:glib-2.0 glibconfig.h:glib-2.0/include hb.h:harfbuzz)
        string(REPLACE ":" ";" _h "${_h}")
        list(GET _h 0 _f)
        list(GET _h 1 _d)
        string(MAKE_C_IDENTIFIER "MENU_${_f}" _v)
        find_path(${_v} ${_f} PATH_SUFFIXES ${_d} lib/${CMAKE_LIBRARY_ARCHITECTURE}/${_d} lib64/${_d} lib/${_d} REQUIRED)
        set_property(SOURCE options_menu.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${${_v}}")
    endforeach()
    foreach(_l pangocairo-1.0 pango-1.0 cairo gobject-2.0)
        find_library(MENU_LIB_${_l} ${_l} REQUIRED)
        target_link_libraries(${PROJECT_NAME} PRIVATE "${MENU_LIB_${_l}}")
    endforeach()
    # FFmpeg's libraries sit next to the executable, as on Windows. The old kind
    # of rpath also serves what those libraries load themselves.
    target_link_options(${PROJECT_NAME} PRIVATE "LINKER:-rpath,$ORIGIN" "LINKER:--disable-new-dtags")
endif()
# Xbox button icons (button_icons.cpp): the atlas, embedded as a byte array.
set(_icons_png "${CMAKE_CURRENT_SOURCE_DIR}/../assets/button_icons_xbox.png")
set(_icons_c "${CMAKE_CURRENT_BINARY_DIR}/button_icons_png.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_icons_png}")
file(READ "${_icons_png}" _icons_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _icons_hex "${_icons_hex}")
file(WRITE "${_icons_c}" "const unsigned char g_button_icons_png[] = {${_icons_hex}};\nconst unsigned int g_button_icons_png_size = sizeof g_button_icons_png;\n")
target_sources(${PROJECT_NAME} PRIVATE button_icons.cpp "${_icons_c}")
# Translated menus (mods.cpp, Language option): lang/<code>.txt, embedded.
# The order is settings.ini's Language: add new ones at the end.
set(_lang_c "${CMAKE_CURRENT_BINARY_DIR}/lang_txt.c")
set(_lang_src "")
set(_lang_tab "")
foreach(_code fr es de it pt nl ru ja zh zhs pl sv da no fi ca id cs hu ro tr uk el vi ko ar he th hi)
    set(_game "g_lang_${_code}_txt")
    foreach(_part "${_code}" "shaped/${_code}")      # the second: the game's texts in cells (tools/shape.py)
        set(_txt "${CMAKE_CURRENT_SOURCE_DIR}/../lang/${_part}.txt")
        if(EXISTS "${_txt}")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_txt}")
            file(READ "${_txt}" _hex HEX)
            string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _hex "${_hex}")
            string(REPLACE "/" "_" _name "g_lang_${_part}_txt")
            string(APPEND _lang_src "const unsigned char ${_name}[] = {${_hex}0};\n")
            set(_game "${_name}")
        endif()
    endforeach()
    string(APPEND _lang_tab "{\"${_code}\", g_lang_${_code}_txt, sizeof g_lang_${_code}_txt - 1, ${_game}, sizeof ${_game} - 1},\n")
endforeach()
string(APPEND _lang_src "const struct DivaLang { const char* code; const unsigned char* txt; unsigned int size; const unsigned char* game; unsigned int game_size; } g_langs[] = {\n${_lang_tab}};\nconst unsigned int g_lang_count = sizeof g_langs / sizeof g_langs[0];\n")
file(CONFIGURE OUTPUT "${_lang_c}" CONTENT "${_lang_src}" @ONLY)
target_sources(${PROJECT_NAME} PRIVATE "${_lang_c}")
# Pictures of words, embedded: the tutorials' blackboard (tools/make_tutorial.py),
# the buttons and titles in every language (tools/make_buttons.py), the letters
# the game's font lacks (tools/make_font.py).
foreach(_pic tutorial buttons font)
    set(_pic_bin "${CMAKE_CURRENT_SOURCE_DIR}/../lang/${_pic}.bin")
    set(_pic_c "${CMAKE_CURRENT_BINARY_DIR}/${_pic}_bin.c")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_pic_bin}")
    file(READ "${_pic_bin}" _pic_hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _pic_hex "${_pic_hex}")
    file(WRITE "${_pic_c}" "const unsigned char g_${_pic}[] = {${_pic_hex}};\nconst unsigned int g_${_pic}_size = sizeof g_${_pic};\n")
    target_sources(${PROJECT_NAME} PRIVATE "${_pic_c}")
endforeach()

target_include_directories(${PROJECT_NAME} PRIVATE
    "${RECOMP_DIR}"                            # the generated ppu_recomp.h
    "${PS3RECOMP_DIR}/include"
    "${PS3RECOMP_DIR}/runtime/ppu"
    "${PS3RECOMP_DIR}/runtime/spu"
    "${PS3RECOMP_DIR}/runtime/memory"
    "${PS3RECOMP_DIR}/runtime/syscalls"
    "${PS3RECOMP_DIR}/runtime/platform"        # win32_compat.h and friends
    "${PS3RECOMP_DIR}/libs/video"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    ps3recomp_runtime
)

# The runtime is C++, and on Apple also Objective-C. Letting CMake infer the
# link language from the generated C would leave the C++ standard library out.
set_target_properties(${PROJECT_NAME} PROPERTIES LINKER_LANGUAGE CXX)

# Windows system import libraries. dbghelp symbolizes crash-handler addresses
# against the PDB, user32 and gdi32 are what the backend's window and its GDI
# present are made of, and winmm is timeBeginPeriod. None of the four names
# anything a POSIX linker can find; the D3D12 backend's own imports come in
# through the #pragma comment(lib) in libs/video/rsx_d3d12_backend.c.
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        dbghelp
        bcrypt
        user32
        gdi32
        winmm
    )
endif()
if(MINGW)
    # The #pragma comment(lib) imports, spelt out for the MinGW linker. -static:
    # libc++ and libunwind go into the executable, so no toolchain DLL ships beside it.
    target_link_libraries(${PROJECT_NAME} PRIVATE d3d12 dxgi d3dcompiler gdiplus)
    target_link_options(${PROJECT_NAME} PRIVATE -static "-Wl,--pdb=")
endif()

# ---------------------------------------------------------------------------
# Compiler-specific flags
# ---------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(${PROJECT_NAME} PRIVATE
        -Wall -Wextra -Wno-unused-parameter
        -fno-strict-aliasing
        # The lift spells PPC arithmetic as signed C arithmetic, which must wrap;
        # without this, clang exploits overflow UB (e.g. folds "x*x < 0" to false).
        -fwrapv
        # The target-wide -O1 the SPU note above relies on, for a build whose
        # configuration sets no optimisation level (no CMAKE_BUILD_TYPE, or one
        # CMake has no defaults for). Without it every lifted PPU TU compiled at
        # -O0: each static inline helper (ppc_rlw64, vmx_w, vm_read32_inl) is a
        # real call that spills to the stack, and those calls were most of the
        # PPU thread's profile. -O1 keeps the huge TUs' build time sane. Debug
        # and the optimised configurations keep their own levels.
        $<$<NOT:$<CONFIG:Debug,Release,RelWithDebInfo,MinSizeRel>>:-O1>
    )
elseif(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W3 /wd4100 /wd4244 /wd4267
        /Zc:__cplusplus         # report correct __cplusplus value
        # ppu_recomp.h defines PPU_FENCE, the lowering of the guest's
        # sync/lwsync/eieio/isync, and in C that is <stdatomic.h>. The lifter
        # writes C++ by default, but --single-file writes ppu_recomp.c, and a
        # port that took it would not compile without this. The runtime's own
        # build already carries the same flag for the same reason.
        /experimental:c11atomics
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        _CRT_SECURE_NO_WARNINGS
    )
endif()

# The lifted translation units are machine-generated and can run to hundreds of
# thousands of lines each, so they get their own flags:
#
#   - warnings off. They are about generated code and nobody will act on them,
#     and at this volume they bury the diagnostics that matter.
#   - no floating-point contraction. arm64 fuses a multiply and an add by
#     default; a PPC fmadd is spelt as one where the lifter means one.
#   - /bigobj on MSVC. A single lifted file routinely passes the 65,536-section
#     limit of the default object format.
if(MSVC)
    # clang-cl: line tables only. Full debug info on the lifted TUs was most of
    # the build's memory; function names and lines (crash stacks) are kept.
    set(RECOMP_DEBUG_OPT "")
    if(CMAKE_C_COMPILER_ID MATCHES "Clang")
        set(RECOMP_DEBUG_OPT ";-gline-tables-only")
    endif()
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "/w;/bigobj${RECOMP_DEBUG_OPT}")
else()
    # -O1 and no debug info, as Age of Calamity builds its generated code: most of
    # the build's time and memory go into these files, -O2 buys little on them.
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-w;-ffp-contract=off;-O1;-g0")
    # The clang 19 of NDK r28c crashes at -O1 on func_00711184 (register coalescer, ARM only).
    if(ANDROID_ABI STREQUAL "arm64-v8a")
        set_source_files_properties("${RECOMP_DIR}/ppu_recomp_003.cpp" PROPERTIES
            COMPILE_OPTIONS "-w;-ffp-contract=off;-O2;-g0")
    endif()
endif()

# ---------------------------------------------------------------------------
# Build extensions (optional; see cmake/PortExtensions.cmake)
# ---------------------------------------------------------------------------
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PortExtensions.cmake")
port_apply_extensions(${PROJECT_NAME})

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)

# ---------------------------------------------------------------------------
# The window launcher (macOS)
# ---------------------------------------------------------------------------
# A title that replaces its executable (sys_game_process_exitspawn, done by a
# port as an exec) loses its window with the old process image. The launcher
# holds the window for the whole session instead: it runs the port with
# PS3RECOMP_HOST_SURFACES set, the Metal backend renders into IOSurfaces it
# shares (libs/video/rsx_host_surface.h), and the image an exec brings up
# attaches to the same window again. One Objective-C file and no runtime
# library, so it builds in seconds:
#
#   ./MyGameRecomp_window [--title T] [--size WxH] -- ./MyGameRecomp <args>
if(APPLE)
    enable_language(OBJC)
    add_executable(${PROJECT_NAME}_window "${PS3RECOMP_DIR}/tools/host_window/host_window.m")
    target_include_directories(${PROJECT_NAME}_window PRIVATE "${PS3RECOMP_DIR}/libs/video")
    target_compile_definitions(${PROJECT_NAME}_window PRIVATE HOST_WINDOW_TITLE="${PROJECT_NAME}")
    target_compile_options(${PROJECT_NAME}_window PRIVATE -fobjc-arc -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(${PROJECT_NAME}_window PRIVATE
        "-framework AppKit" "-framework Metal" "-framework QuartzCore" "-framework IOSurface")
    install(TARGETS ${PROJECT_NAME}_window RUNTIME DESTINATION bin)
endif()

# ---------------------------------------------------------------------------
# DivaF2nd.exe: double-click launcher (run.cmd's settings, no console window).
# build.cmd copies it to the repository root, where it looks for the game.
# ---------------------------------------------------------------------------
if(WIN32)
    add_executable(DivaF2nd WIN32 launcher/launcher.c launcher/options.c app.rc)
    target_compile_definitions(DivaF2nd PRIVATE UNICODE _UNICODE)
    target_link_libraries(DivaF2nd PRIVATE user32)
    if(MSVC)
        target_link_options(DivaF2nd PRIVATE /ENTRY:wWinMainCRTStartup)
    elseif(MINGW)
        # -municode: the wWinMain entry point.
        target_link_options(DivaF2nd PRIVATE -municode -static)
    endif()

    # "DivaF2nd Setup.exe": the setup window of the release zip (launcher/setup.c).
    add_executable(DivaF2ndSetup WIN32 launcher/setup.c launcher/options.c setup.rc)
    set_target_properties(DivaF2ndSetup PROPERTIES OUTPUT_NAME "DivaF2nd Setup")
    target_compile_definitions(DivaF2ndSetup PRIVATE UNICODE _UNICODE)
    target_link_libraries(DivaF2ndSetup PRIVATE user32 gdi32 comctl32 comdlg32 shell32 ole32)
    if(MSVC)
        target_link_options(DivaF2ndSetup PRIVATE /ENTRY:wWinMainCRTStartup)
    elseif(MINGW)
        target_link_options(DivaF2ndSetup PRIVATE -municode -static)
    endif()
endif()
