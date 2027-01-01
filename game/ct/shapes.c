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
    /* Painted as one picture, or a craft seen from above: nothing on it
       stands up from the rest. The picture from above orbit, the beast and
       its insides, the speed lines, the frozen peak; the winged ships, the
       hangar. */
    static const unsigned char flat[] = {0x17, 0x1D, 0x2E, 0x35, 0x30, 0x22, 0x1A, 0x27};
    for (size_t k = 0; k < sizeof flat; k++)
        if (flat[k] == tileset)
            return "________________________________";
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
    /* The lava castle's railings, 16 px wide across two cells */
    {0x29, 0x014, "_2_2"}, {0x29, 0x015, "2_2_"}, {0x29, 0x0C2, "2222"}, {0x29, 0x0C3, "2_2_"}, {0x29, 0x0C4, "_2_2"},
    {0x29, 0x0C5, "2222"}, {0x29, 0x0D2, "_2_2"}, {0x29, 0x0D3, "2_2_"}, {0x29, 0x0D4, "_2_2"}, {0x29, 0x0D5, "2_2_"},
    {0x29, 0x0E2, "_2_2"}, {0x29, 0x0E3, "2_2_"}, {0x29, 0x0E4, "_2_2"}, {0x29, 0x0E5, "2_2_"}, {0x29, 0x154, "_2_2"},
    {0x29, 0x164, "_2_2"}, {0x29, 0x166, "_2_2"}, {0x29, 0x167, "2_2_"}, {0x29, 0x16A, "_2_2"}, {0x29, 0x16B, "2_2_"},
    {0x29, 0x176, "_2_2"}, {0x29, 0x177, "2_2_"}, {0x29, 0x17A, "_2_2"}, {0x29, 0x17B, "2_2_"}, {0x29, 0x18E, "__2_"},
    {0x29, 0x18F, "___2"}, {0x29, 0x1C8, "_2_2"}, {0x29, 0x1C9, "2222"}, {0x29, 0x1CB, "2_2_"}, {0x29, 0x1DA, "2_2_"},
    {0x29, 0x1DB, "2_2_"},
};

const char *ct_shapes_quads(int tileset, int metatile)
{
    for (size_t k = 0; k < sizeof quads / sizeof *quads; k++)
        if (quads[k].tileset == tileset && quads[k].metatile == metatile)
            return quads[k].q;
    return NULL;
}
