/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "steamkeys.h"

#include <SDL.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>

/* (Windows 8; not in every mingw header) */
typedef struct { int device, origin; } message_source;
enum { ORIGIN_INJECTED = 2 };
static BOOL (WINAPI *get_source)(message_source *);
static SDL_atomic_t here;

/* SDL calls this while Windows hands it the message, so the message's
   source can still be asked for. */
static int SDLCALL filter(void *user, SDL_Event *e)
{
    (void)user;
    message_source s = {0};
    switch (e->type) {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
    case SDL_TEXTINPUT:
    case SDL_MOUSEMOTION:
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    case SDL_MOUSEWHEEL:
        return !(SDL_AtomicGet(&here) && get_source(&s) && s.origin == ORIGIN_INJECTED);
    default:
        return 1;
    }
}

void steamkeys_init(void)
{
    HMODULE m = GetModuleHandleA("user32.dll");
    FARPROC p = m ? GetProcAddress(m, "GetCurrentInputMessageSource") : NULL;
    if (!p)
        return;
    memcpy(&get_source, &p, sizeof p);
    SDL_SetEventFilter(filter, NULL);
}

void steamkeys_update(int on)
{
    int found = 0;
    for (int k = 0; on && k < SDL_NumJoysticks(); k++)
        /* 11ff is Steam Input's own pad: then the desktop layout is off */
        found |= SDL_JoystickGetDeviceVendor(k) == 0x28de && SDL_JoystickGetDeviceProduct(k) != 0x11ff;
    if (found != SDL_AtomicGet(&here))
        fprintf(stderr, "ct_sdl: Steam's desktop keys: %s\n", found ? "ignored" : "as any others");
    SDL_AtomicSet(&here, found);
}
#else
void steamkeys_init(void) {}
void steamkeys_update(int on) { (void)on; }
#endif
