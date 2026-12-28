cmake_minimum_required(VERSION 3.20)
project(FinalFantasyMysticQuestSNESRecomp C CXX)

set(CMAKE_C_STANDARD 11)

# Release pin for lobby matching. Release builds stamp the VERSION file so two
# peers can prove they are the same build; everything else stamps "dev".
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" _GAME_VER_RAW)
string(STRIP "${_GAME_VER_RAW}" GAME_RELEASE_VERSION)
set(SNESRECOMP_BUILD_VERSION "" CACHE STRING
    "Lobby release pin (empty = Release uses VERSION, else dev)")
if(SNESRECOMP_BUILD_VERSION STREQUAL "")
    get_property(_is_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(_is_multi)
        set(SNESRECOMP_BUILD_VERSION "$<IF:$<CONFIG:Release>,${GAME_RELEASE_VERSION},dev>")
    elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
        set(SNESRECOMP_BUILD_VERSION "${GAME_RELEASE_VERSION}")
    else()
        set(SNESRECOMP_BUILD_VERSION "dev")
    endif()
endif()

set(SNESRECOMP_ROOT "${CMAKE_SOURCE_DIR}/snesrecomp" CACHE PATH
    "Path to the snesrecomp checkout used by this game")
if(NOT EXISTS "${SNESRECOMP_ROOT}/runner/runner.cmake")
    message(FATAL_ERROR
        "snesrecomp submodule missing at ${SNESRECOMP_ROOT}.\n"
        "Run: git submodule update --init --recursive")
endif()
# Mod packages are part of every project, not an option. The launcher's Mods
# page, the .snesmod loader, the trusted-plugin registry and netplay's mod-set
# gate all hang off this one switch; a build without it cannot exchange mods
# with a peer that has them, and the framework says so at every lobby init.
# Must precede the include: runner.cmake reads it to add the loader sources.
set(SNESRECOMP_ENABLE_MODS ON CACHE BOOL
    "Mod package loader + trusted plugins (required for every title)" FORCE)

# Profile-guided optimization (HANDOFF.md, 2026-12-27; snesrecomp
# docs/PERFORMANCE.md). A profile fits one compiler version and one system, so
# both are in its name and any other build goes without. It is made by
# playing an instrumented build (SNESRECOMP_PGO=GENERATE), never committed, and
# not used for randomizer seeds, whose generated code differs.
string(REGEX MATCH "^[0-9]+" _clang_major "${CMAKE_C_COMPILER_VERSION}")
string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" _pgo_host)
set(_pgo_file "${CMAKE_SOURCE_DIR}/pgo/${_pgo_host}-clang${_clang_major}.profdata")
if(NOT SNESRECOMP_PGO STREQUAL "GENERATE")
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND EXISTS "${_pgo_file}" AND NOT FFMQ_RANDOMIZER)
        set(SNESRECOMP_PGO "${_pgo_file}" CACHE STRING "" FORCE)
        # Ninja does not see a changed profile, and parts built with two
        # different ones do not link: a new profile changes every command line.
        file(SHA256 "${_pgo_file}" _pgo_hash)
        string(SUBSTRING "${_pgo_hash}" 0 12 _pgo_hash)
        add_compile_definitions(FFMQ_PGO_PROFILE=0x${_pgo_hash})
    elseif(SNESRECOMP_PGO STREQUAL _pgo_file)
        set(SNESRECOMP_PGO "" CACHE STRING "" FORCE)   # the profile is gone
    endif()
endif()
if(SNESRECOMP_PGO)
    # Static functions are named after their source file. Without its folder,
    # the profile fits a build in any folder (and holds nobody's folder names).
    add_compile_options("SHELL:-mllvm -static-func-strip-dirname-prefix=99")
endif()

include(${SNESRECOMP_ROOT}/runner/runner.cmake)

# Randomizer seeds (launcher/Randomizer, docs/RANDOMIZER.md). The Companion
# makes a seed ROM with the official FFMQ Randomizer and builds it in a build
# tree of its own (build-rando/) with these four values; the defaults are the
# original game. A seed build verifies its ROM against the seed's own identity
# file, which the Companion writes from the bytes it just generated.
set(FFMQ_ROM_IDENTITY "${CMAKE_SOURCE_DIR}/rom_identity.txt" CACHE FILEPATH
    "ROM identity the game is built for")
set(FFMQ_GEN_DIR "${CMAKE_SOURCE_DIR}/src/gen" CACHE PATH
    "Generated code to build")
set(FFMQ_MOD_CATALOG "${CMAKE_SOURCE_DIR}/mods/preloaded" CACHE PATH
    "Mod catalog to stage beside the game")
option(FFMQ_RANDOMIZER "Build a randomizer seed (no achievements, seed-safe options only)" OFF)

add_executable(FinalFantasyMysticQuestSNESRecomp
    ${SNESRECOMP_RUNNER_SOURCES}
    src/main.c
    src/host_contract.c
    src/game_rtl.c
    src/ffmq_bridge.c
    src/ffmq_playtest.c
    src/ffmq_field.c
    src/ffmq_flags.c
    src/ffmq_random.c
    src/ffmq_battle.c
    src/ffmq_dispatch.c
    src/ffmq_run.c
    src/ffmq_widescreen.c
    src/ffmq_cheats.c
    src/ffmq_qol.c
    src/ffmq_ra.c
    src/ffmq_settings.c
    src/ffmq_jukebox.c
    src/gen_stubs.c
)

# Exe icon (Explorer, taskbar and the SDL window): original art, see
# assets/icons/README.md.
if(WIN32)
    enable_language(RC)
    target_sources(FinalFantasyMysticQuestSNESRecomp PRIVATE assets/icons/ffmq-game.rc)
endif()

# ROM identity. rom_identity.txt is the one place the digests live: the build
# turns it into snesrecomp_rom_identity.h (SNESRECOMP_ROM_EXPECTED_SHA256 and
# friends) for src/main.c, and tools/regen.sh, scripts/package_release.sh and
# the release workflow read the same file. A revision bump is one edit there.
snesrecomp_rom_identity(FinalFantasyMysticQuestSNESRecomp ${FFMQ_ROM_IDENTITY})

# Generated recompiler output. Not committed: it is derived from a copyrighted
# ROM, so every developer regenerates it locally from their own copy -- and a
# release does not ship it either: the Companion generates it on the player's
# machine from their own ROM before it configures this build.
snesrecomp_target_generated_code(FinalFantasyMysticQuestSNESRecomp ${FFMQ_GEN_DIR})

# The mod catalog. This names WHERE the packages are; the framework owns the
# layout they are staged into beside the executable, and stages them on every
# build OF THE EXECUTABLE -- including the Companion's build on a player's
# machine, which builds only this target and would skip a sibling ALL target. mods/preloaded/packages/ holds reviewed, default-disabled
# packages; players install .snesmod archives through the launcher.
# snesrecomp/docs/MOD_PACKAGES.md.
#
# It used to be `snesrecomp_target_stage_dir(... ${CMAKE_SOURCE_DIR}/mods mods)`
# -- the destination spelled per title, which is how three ports in the same
# workspace ended up shipping an empty Mods page and nothing said so. Declaring
# it is now also enforced: a project with packages that never calls this fails
# to configure.
snesrecomp_target_mod_catalog(FinalFantasyMysticQuestSNESRecomp ${FFMQ_MOD_CATALOG})
if(FFMQ_RANDOMIZER)
    target_compile_definitions(FinalFantasyMysticQuestSNESRecomp PRIVATE FFMQ_RANDOMIZER=1)
endif()
# The toolkit's GLSL presets (CRT, LCD, sharp pixels, xBRZ, HQx) beside the exe
# in assets/shaders, with their licenses. Picked in the settings menu.
snesrecomp_target_shader_presets(FinalFantasyMysticQuestSNESRecomp)
# Any other directory the game reads exe-relative (a translations/ table, ...)
# is staged with snesrecomp_target_stage_dir, never with a separate ALL target.

# The music-pack importer and the music/ guide (docs/MUSIC.md). Copied file by
# file, not with snesrecomp_target_stage_dir: that replaces the whole folder,
# and music/ holds the tracks the player imported.
# The two scripts are for Windows; elsewhere the Companion imports the music.
set(_music_scripts)
if(WIN32)
    set(_music_scripts COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/player/Import Music Pack.cmd"
        "${CMAKE_SOURCE_DIR}/player/import_music.ps1"
        "$<TARGET_FILE_DIR:FinalFantasyMysticQuestSNESRecomp>")
endif()
add_custom_command(TARGET FinalFantasyMysticQuestSNESRecomp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:FinalFantasyMysticQuestSNESRecomp>/music"
    ${_music_scripts}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/player/music/README.txt"
        "$<TARGET_FILE_DIR:FinalFantasyMysticQuestSNESRecomp>/music"
    COMMENT "FinalFantasyMysticQuestSNESRecomp: staging the music-pack importer"
    VERBATIM)

# A release pack (SOURCE_REVISIONS ships only in release zips): every
# successful build copies it beside the game, so the Companion launcher can
# tell a game built from this source from one built before an update
# (launcher/SetupPack.cs) and ask for Game setup first.
if(EXISTS "${CMAKE_SOURCE_DIR}/SOURCE_REVISIONS")
    add_custom_command(TARGET FinalFantasyMysticQuestSNESRecomp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/SOURCE_REVISIONS"
            "$<TARGET_FILE_DIR:FinalFantasyMysticQuestSNESRecomp>/SOURCE_REVISIONS"
        COMMENT "FinalFantasyMysticQuestSNESRecomp: stamping the build with SOURCE_REVISIONS"
        VERBATIM)
endif()

# RetroAchievements sign-in for players without a launcher (docs/RETROACHIEVEMENTS.md):
# the .cmd and its PowerShell script, copied beside the executable file by file
# like the music importer, so retroachievements.token beside them is never
# touched by a build. The script's User-Agent carries the build's version.
if(WIN32)
    set(FFMQ_RA_VERSION "${SNESRECOMP_BUILD_VERSION}")
    if(FFMQ_RA_VERSION MATCHES "[$<>]")
        set(FFMQ_RA_VERSION "${GAME_RELEASE_VERSION}")
    endif()
    configure_file("${CMAKE_SOURCE_DIR}/player/retroachievements_signin.ps1"
        "${CMAKE_BINARY_DIR}/player/retroachievements_signin.ps1" @ONLY NEWLINE_STYLE CRLF)
    add_custom_command(TARGET FinalFantasyMysticQuestSNESRecomp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/player/RetroAchievements Sign-In.cmd"
            "${CMAKE_BINARY_DIR}/player/retroachievements_signin.ps1"
            "$<TARGET_FILE_DIR:FinalFantasyMysticQuestSNESRecomp>"
        COMMENT "FinalFantasyMysticQuestSNESRecomp: staging the RetroAchievements sign-in"
        VERBATIM)
endif()

target_include_directories(FinalFantasyMysticQuestSNESRecomp PRIVATE
    ${SNESRECOMP_RUNNER_INCLUDE_DIRS}
    # common_rtl.c includes "config.h": the desktop key-map / Config contract
    # the framework host supplies (snesrecomp_target_desktop_host below).
    ${SNESRECOMP_ROOT}/runner/src/desktop
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/recomp
)
target_link_libraries(FinalFantasyMysticQuestSNESRecomp PRIVATE ${SNESRECOMP_RUNNER_LIBRARIES})
target_compile_definitions(FinalFantasyMysticQuestSNESRecomp PRIVATE
    SNES_GAME_VERSION="${SNESRECOMP_BUILD_VERSION}"
    SNES_GAME_TITLE="Final Fantasy Mystic Quest"
)
snesrecomp_target_sdl(FinalFantasyMysticQuestSNESRecomp)

# The desktop host: ROM resolution, config.ini + [KeyMap],
# window + SDL/OpenGL presenters, audio, gamepads, the save-state browser and
# rewind filmstrip, the pacing clock, crash handlers and the post-mortem
# report. src/main.c is the shim that names this title and supplies its
# hooks; the host is the framework's and improves on a submodule pull.
# Add TIER2 once this port reads the interpreter-gap manifest after each run.
snesrecomp_target_desktop_host(FinalFantasyMysticQuestSNESRecomp)
# rom.cfg (the ROM the wizard set this project up from; git-ignored) is
# staged beside the executable when none is there yet, so the first launch
# opens on that dump rather than asking for one.
snesrecomp_target_rom_cache(FinalFantasyMysticQuestSNESRecomp)

# No recomp-ui: the Companion Launcher (launcher/) is the only launcher. Without
# RECOMP_LAUNCHER the host takes the ROM from --rom, rom.cfg or a file picker.
# The Companion also builds a release from the player's ROM (launcher/SetupBuild.cs).

# Netplay is not built into this target.
# No multitap: two seats, one controller per port.
