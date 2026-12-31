/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SDL_GetPrefPath, with '/' separators on Windows (the callers cut paths at
 * '/') and $XDG_DATA_HOME honoured there too, so the tests' own data dir
 * (CMakeLists.txt) keeps them away from the player's saves. */
#ifndef CT_PREFPATH_H
#define CT_PREFPATH_H
#include <SDL.h>
#ifdef _WIN32
char *ct_pref_path(const char *org, const char *app);
#else
#define ct_pref_path SDL_GetPrefPath
#endif
#endif
