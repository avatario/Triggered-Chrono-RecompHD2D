/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "prefpath.h"
#ifdef _WIN32
char *ct_pref_path(const char *org, const char *app)
{
    const char *xdg = SDL_getenv("XDG_DATA_HOME");
    char *p;
    if (xdg && *xdg) {
        size_t n = strlen(xdg) + strlen(org) + strlen(app) + 4;
        if (!(p = SDL_malloc(n)))
            return NULL;
        snprintf(p, n, "%s/%s/%s/", xdg, org, app);
        for (char *s = p + 1; *s; s++)
            if (*s == '/' || *s == '\\') {
                *s = 0;
                mkdir(p, 0755);
                *s = '/';
            }
        return p;
    }
    p = SDL_GetPrefPath(org, app);
    for (char *s = p; s && *s; s++)
        if (*s == '\\')
            *s = '/';
    return p;
}

/* Before main: files that rename main to SDL_main are not used here
   (SDL_MAIN_HANDLED), and the window is not scaled up blurred by Windows. */
__attribute__((constructor)) static void win_sdl_setup(void)
{
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
}
#else
typedef int ct_prefpath_unused;
#endif
