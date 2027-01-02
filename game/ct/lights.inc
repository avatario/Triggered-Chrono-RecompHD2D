/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ct_scene_light: map, x, y, height, r, g, b, amount, reach, way; a map's in a
 * row. One without a reach: how much darker the place is for them. */
/* The bridge: the sun low behind it */
{0x087, 0, 0, 0, 0, 0, 0, 34, 0, 0},
{0x087, 256, 72, 46, 255, 214, 150, 120, 300, CT_LIGHT_STEADY},
{0x087, 512, 72, 46, 255, 214, 150, 80, 260, CT_LIGHT_STEADY},
{0x087, 784, 72, 46, 255, 214, 150, 120, 300, CT_LIGHT_STEADY},
/* A carpet among the stars */
{0x0AD, 0, 0, 0, 0, 0, 0, 30, 0, 0},
{0x0AD, 52, 84, 62, 130, 125, 255, 110, 220, CT_LIGHT_PULSE},
{0x0AD, 196, 150, 58, 160, 110, 255, 105, 220, CT_LIGHT_PULSE},
{0x0AD, 120, 78, 34, 255, 160, 100, 95, 120, CT_LIGHT_FLAME},
/* The lab: what hums behind its walls, one lamp that fails */
{0x0DB, 0, 0, 0, 0, 0, 0, 66, 0, 0},
{0x0DB, 64, 326, 24, 176, 110, 255, 100, 130, CT_LIGHT_PULSE},
{0x0DB, 194, 326, 24, 176, 110, 255, 100, 130, CT_LIGHT_PULSE},
{0x0DB, 128, 396, 78, 196, 226, 255, 95, 170, CT_LIGHT_FAULTY},
{0x0DB, 26, 420, 20, 255, 60, 40, 70, 80, CT_LIGHT_ALARM},
{0x0DB, 230, 420, 20, 255, 60, 40, 70, 80, CT_LIGHT_ALARM},
/* The factory: its machines' glow, alarms between them, consoles, what leaks */
{0x0E6, 0, 0, 0, 0, 0, 0, 78, 0, 0},
{0x0E6, 64, 530, 26, 255, 150, 60, 95, 88, CT_LIGHT_FLAME},
{0x0E6, 160, 530, 26, 255, 150, 60, 95, 88, CT_LIGHT_FLAME},
{0x0E6, 256, 530, 26, 255, 150, 60, 95, 88, CT_LIGHT_FLAME},
{0x0E6, 352, 530, 26, 255, 150, 60, 95, 88, CT_LIGHT_FLAME},
{0x0E6, 112, 574, 40, 255, 50, 30, 90, 100, CT_LIGHT_ALARM},
{0x0E6, 304, 574, 40, 255, 50, 30, 90, 100, CT_LIGHT_ALARM},
{0x0E6, 208, 586, 62, 200, 222, 255, 80, 130, CT_LIGHT_FAULTY},
{0x0E6, 430, 590, 40, 200, 222, 255, 70, 100, CT_LIGHT_STEADY},
{0x0E6, 368, 736, 22, 255, 196, 70, 85, 90, CT_LIGHT_STEADY},
{0x0E6, 190, 810, 22, 255, 196, 70, 75, 80, CT_LIGHT_STEADY},
{0x0E6, 224, 736, 22, 255, 196, 70, 70, 75, CT_LIGHT_STEADY},
{0x0E6, 272, 750, 12, 90, 255, 110, 80, 64, CT_LIGHT_PULSE},
{0x0E6, 352, 980, 12, 90, 255, 110, 80, 64, CT_LIGHT_PULSE},
{0x0E6, 128, 980, 12, 90, 255, 110, 80, 64, CT_LIGHT_PULSE},
/* The great plane: its six engines burn */
{0x16E, 105, 118, 12, 255, 150, 62, 120, 74, CT_LIGHT_FLAME},
{0x16E, 153, 118, 12, 255, 150, 62, 120, 74, CT_LIGHT_FLAME},
{0x16E, 201, 118, 12, 255, 150, 62, 120, 74, CT_LIGHT_FLAME},
{0x16E, 326, 118, 12, 255, 150, 62, 120, 74, CT_LIGHT_FLAME},
{0x16E, 374, 118, 12, 255, 150, 62, 120, 74, CT_LIGHT_FLAME},
{0x16E, 422, 118, 12, 255, 150, 62, 120, 74, CT_LIGHT_FLAME},
