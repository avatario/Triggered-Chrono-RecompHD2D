/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * port: a Steam Controller read by SDL's own driver, while Steam runs too:
 * Steam's desktop layout then types a key or moves the mouse for every
 * button as well (Backspace for X: a rewind). While such a controller is
 * here, keys and mouse events that a program made are dropped; those of a
 * real keyboard and mouse are not. Windows only; elsewhere these do
 * nothing. */
#ifndef CT_STEAMKEYS_H
#define CT_STEAMKEYS_H

/* After SDL_Init. */
void steamkeys_init(void);
/* After controllers came or went, on the thread that reads events. on: the
   native driver is in use. */
void steamkeys_update(int on);

#endif
