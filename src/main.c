/*
 * Final Fantasy Mystic Quest — desktop host shim.
 *
 * Identity and hooks, nothing else. The host itself is the framework's
 * (snesrecomp/runner/src/desktop/host_main.h): the pre-boot launcher, ROM
 * resolution and digest checks, config.ini and keybinds.ini, the window and
 * the SDL / OpenGL presenters, audio, gamepads, the in-game save-state
 * browser and rewind filmstrip, the OSD, the pacing clock, crash handlers and
 * the post-mortem report, mod packages, Generate & rebuild, and the netplay
 * barrier when the project is built with it. A fix there reaches this
 * project on a submodule pull; nothing in this file needs to change for it.
 *
 * This file used to BE the host -- a ~700-line copy made at scaffold time --
 * so every project scaffolded before a fix kept the bug. Two ports of the
 * same game, a week apart, had different hosts.
 *
 * Nothing here ever ships a ROM. The player supplies one; the host makes
 * that easy (launcher, then positional argument, then a copy beside the
 * executable, then the rom.cfg cache, then a file picker) and checks what it
 * is handed against the digests in rom_identity.txt.
 *
 * Grow this file only with what is specific to THIS title: a custom
 * presenter (prepare_frame / draw_frame), an SPC player, a pacing rule
 * (keep_pacing_debt), a Mods provider. See SnesDesktopHostGame for the
 * complete list of hooks and what each is for.
 */

#include <stdlib.h>
#include "host_main.h"
#include "game_rtl.h"
#include "ffmq_jukebox.h"
#include "ffmq_settings.h"
#include "ffmq_widescreen.h"
#include "snesrecomp_rom_identity.h"  /* generated from rom_identity.txt */

#ifndef __ANDROID__
#define SDL_MAIN_HANDLED 1
#endif
#include "desktop/sdl_compat.h"
#ifdef __ANDROID__
/* SDLActivity loads libmain.so and dlsyms its SDL_main. */
#define main SDL_main
#endif

#ifndef SNES_GAME_VERSION
#define SNES_GAME_VERSION "dev"
#endif

/* Both USA printings, so a player holding the other one is told which one it
 * is instead of "not a known dump". Only the dump in rom_identity.txt runs. */
static const SnesRomRevision kRomRevisions[] = {
#ifdef FFMQ_RANDOMIZER
    /* A seed build runs only the seed ROM the Companion made for it. */
    { "Final Fantasy Mystic Quest Randomizer seed",
      SNESRECOMP_ROM_EXPECTED_SHA256, NULL, SNESRECOMP_ROM_EXPECTED_CRC32, NULL },
#else
    { "Final Fantasy - Mystic Quest (USA) (Rev 1)",
      SNESRECOMP_ROM_EXPECTED_SHA256, NULL, SNESRECOMP_ROM_EXPECTED_CRC32, NULL },
    { "Final Fantasy - Mystic Quest (USA), the first 1992 printing (v1.0)",
      "6151389f33ce2e53db3cd99592440c0020f5f4668f581ce3bd615bc92077f255",
      "787c535aaca7b57f6b85fc02ceef106f7fe5ea59", "6b19a2c6",
      "This port is built on the later Rev 1 printing (v1.1), the one "
      "RetroAchievements supports; see the README for getting it." },
#endif
};

static const SnesDesktopHostGame kGameHost = {
    .display_name        = "Final Fantasy Mystic Quest",
    .rom_revisions       = kRomRevisions,
    .num_rom_revisions   = (int)(sizeof(kRomRevisions) / sizeof(kRomRevisions[0])),
    .window_title        = "Final Fantasy Mystic Quest",
    .region              = SNESRECOMP_ROM_REGION,
    .rom_file            = SNESRECOMP_ROM_FILE,
    .expected_sha256_hex = SNESRECOMP_ROM_EXPECTED_SHA256,
    .expected_crc32_hex  = SNESRECOMP_ROM_EXPECTED_CRC32,
    .game_id             = SNESRECOMP_ROM_GAME_ID,
    .build_version       = SNES_GAME_VERSION,
    .game_info           = &kGameInfo,
    .num_players         = 1,
    /* Battery-backed SRAM shows the launcher's SAVES panel. Leave NULL for a
     * title without one. The path is exe-relative. */
    .sram_path           = "saves/save.srm",
    /* Widescreen field and world map (src/ffmq_widescreen.c). */
    .native_widescreen   = 1,
    .widescreen_mod      = FfmqWideMod,
    .prepare_frame       = FfmqWidePrepareFrame,
    .draw_frame          = FfmqDrawFrame,   /* widescreen, then the music player */
    .after_config        = FfmqWideAfterConfig,
    /* In-game settings over the frozen game: Escape, or Select+L on a pad
     * (src/ffmq_settings.c lists the mods and cheats there). */
    .settings_menu       = 1,
    /* Optional picture settings, off by default: pixel shape (TV 4:3,
     * square 8:7) and the shared GLSL presets in assets/shaders (CRT, LCD,
     * sharp pixels, xBRZ, HQx). Both are in the settings menu and the
     * setup screen. */
    .display_aspect_supported = 1,
    .shader_supported    = 1,
    .blur_borders_supported = 1,
    .on_machine_ready    = FfmqSettingsInstall,
    /* The song-upload stall (src/ffmq_qol.c, Smooth song changes). */
    .guest_stall         = FfmqGuestStall,
};

#ifndef __ANDROID__
#undef main   /* desktop: keep plain main() even if SDL_main.h remapped it */
#endif
int main(int argc, char **argv)
{
    /* FFMQ streams its sound data to the SPC700 through a byte-by-byte port
     * handshake during the title. On the relative APU timeline the SPC stops
     * answering partway and the title hangs; the master-clock APU timeline
     * matches bsnes v115 write for write. An explicit setting still wins. */
    if (!getenv("SNESRECOMP_APU_MASTER_CLOCK")) {
#ifdef _WIN32
        _putenv_s("SNESRECOMP_APU_MASTER_CLOCK", "1");
#else
        setenv("SNESRECOMP_APU_MASTER_CLOCK", "1", 0);
#endif
    }
#ifdef _WIN32
    /* Window and taskbar icon: icon resource 1 (assets/icons/ffmq-game.rc).
     * Set before SDL starts, as these hints require. */
    SDL_SetHint("SDL_WINDOWS_INTRESOURCE_ICON", "1");
    SDL_SetHint("SDL_WINDOWS_INTRESOURCE_ICON_SMALL", "1");
#endif
    return snesrecomp_desktop_main(&kGameHost, argc, argv);
}
