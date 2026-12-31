/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Static builds: install the tables linked into this program (a game's
 * generated ct_funcs.c and ct_overlays.c) before main runs, and the game's
 * scene description, rumble hook, music watcher and text if it has them
 * (module.h). */
#ifndef CT_TABLES_DEFINE   /* also set by the build */
#define CT_TABLES_DEFINE
#endif
#include "func_table.h"
#include "module.h"

__attribute__((weak)) int ct_game_scene(ct_scene *out);   /* NULL: none linked */
__attribute__((weak)) int ct_game_rumble(long frame);      /* rumble.h; NULL: none */
__attribute__((weak)) extern const ct_music_hooks ct_game_music;
__attribute__((weak)) int ct_game_text(ct_text *out);
__attribute__((weak)) int ct_game_pose(int obj, ct_scene_pose *out, uint8_t *rgba, int max);
__attribute__((weak)) int ct_game_ui(ct_ui_tile *t, int n);
__attribute__((weak)) int ct_game_ui_line(const uint8_t *px, int w, int stride, ct_text_glyph *g, int max);

#if defined(_WIN32) && defined(CT_NO_GAME)
/* port: Windows' linker has no undefined weak symbols: engine-only programs
   say so in the build. */
#define ct_game_scene NULL
#define ct_game_rumble NULL
#define ct_game_text NULL
#define ct_game_pose NULL
#define ct_game_ui NULL
#define ct_game_ui_line NULL
#define CT_GAME_MUSIC NULL
#else
#define CT_GAME_MUSIC (&ct_game_music ? &ct_game_music : NULL)
#endif

__attribute__((constructor)) static void install_linked_tables(void)
{
    const ct_tables t = {ct_funcs, ct_func_count, ct_externs, ct_extern_count,
                         ct_jumptables, ct_jumptable_count, ct_overlay_funcs,
                         ct_overlay_func_count};
    ct_tables_install(&t);
    ct_scene_set_source(ct_game_scene);
    ct_rumble_set_source(ct_game_rumble);
    ct_music_set_source(CT_GAME_MUSIC);
    ct_text_set_source(ct_game_text);
    ct_pose_set_source(ct_game_pose);
    ct_ui_set_source(ct_game_ui, ct_game_ui_line);
}
