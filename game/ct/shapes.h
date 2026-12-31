/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CT_SHAPES_H
#define CT_SHAPES_H

/* Row `row` (0-31) of the tileset's metatiles, 32 letters: metatile m's
   upper half is [2 * (m & 15)], its lower half the next. NULL: the tileset
   has no shapes yet (the renderer guesses from what is blocked). */
const char *ct_shapes_of(int tileset, int row);

/* Metatiles whose left and right halves differ: four letters, top left,
   top right, bottom left, bottom right. NULL: as the sheet says. */
const char *ct_shapes_quads(int tileset, int metatile);

#endif
