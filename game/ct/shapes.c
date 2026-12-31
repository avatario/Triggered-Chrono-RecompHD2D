/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What the things in the game's tilesets are, for the 3D view (shapes.h).
 *
 * The game says which cells are blocked, not what stands on them. This says
 * it, per tileset and 16x16 metatile, as read off the tileset by eye: a
 * grid of 32 rows of 16 metatiles, each two letters, its upper and lower 8
 * px (CT_SHAPE_* in runtime/module.h). There are no pictures here and no
 * game data: the graphics come from the player's ROM. */
#include "shapes.h"

#include <stddef.h>

typedef struct {
    int tileset;
    const char *row[32];
} sheet;

static const sheet sheets[] = {
#include "shapes.inc"
};

const char *ct_shapes_of(int tileset, int row)
{
    for (size_t k = 0; k < sizeof sheets / sizeof *sheets; k++)
        if (sheets[k].tileset == tileset)
            return sheets[k].row[row & 31];
    return NULL;
}
