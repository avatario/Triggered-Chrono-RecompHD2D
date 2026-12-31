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

static const struct {
    int tileset, metatile;
    const char *q;
} quads[] = {
    /* The fair's rows of posts */
    {0x00, 0x1A0, ".PPU"}, {0x00, 0x1A1, "PPUU"}, {0x00, 0x1A2, "P.UP"},
    {0x00, 0x1B0, "UPPU"}, {0x00, 0x1B1, "LL.."}, {0x00, 0x1B2, "PUUP"},
    {0x00, 0x1C0, "PPUP"}, {0x00, 0x1C1, "..PP"}, {0x00, 0x1C2, "PPPU"},
    /* Its bell's arch */
    {0x00, 0x0A5, "MMMM"}, {0x00, 0x0A6, "MMMM"}, {0x00, 0x0A7, "MMMM"},
    {0x00, 0x0B5, "MMMM"}, {0x00, 0x0B6, "MMMM"}, {0x00, 0x0B7, "MMMM"},
    {0x00, 0x0C4, "NNOO"}, {0x00, 0x0C5, "NNOO"}, {0x00, 0x0C7, "NNOO"}, {0x00, 0x0C8, "NNOO"},
    {0x00, 0x0D4, "OOOO"}, {0x00, 0x0D5, "OOOO"}, {0x00, 0x0D7, "OOOO"}, {0x00, 0x0D8, "OOOO"},
    {0x00, 0x0E4, "NNNN"}, {0x00, 0x0E5, "NNNN"}, {0x00, 0x0E7, "NNNN"}, {0x00, 0x0E8, "NNNN"},
    {0x00, 0x0F4, "NNNN"}, {0x00, 0x0F5, "NNNN"}, {0x00, 0x0F7, "NNNN"}, {0x00, 0x0F8, "NNNN"},
    {0x00, 0x1D0, "LU.L"}, {0x00, 0x1D1, "UULL"}, {0x00, 0x1D2, "ULL."},
};

const char *ct_shapes_quads(int tileset, int metatile)
{
    for (size_t k = 0; k < sizeof quads / sizeof *quads; k++)
        if (quads[k].tileset == tileset && quads[k].metatile == metatile)
            return quads[k].q;
    return NULL;
}
