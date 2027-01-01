/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What lives in a place (part of the 3D view; scene3d_life.c): birds, bats,
 * spiders, mice... Pictures only: nothing here is read by the game, and
 * nothing of it stands in anyone's way. */
#ifndef CT_SCENE3D_LIFE_H
#define CT_SCENE3D_LIFE_H
#include "scene3d.h"

/* One frame on. at: the place looked at; reach: how far to either side the
   view goes; rain: how hard it rains, 0-1; seen(x, y): how much of the room at map px (x, y) shows. */
void s3d_life_step(const ct_scene *s, const float at[3], float reach, float rain, float (*seen)(float, float));
/* Two triangles each (drops.frag's kinds 10 and 11). Until the next call. */
const s3d_drop *s3d_life_draw(const s3d_view *v, const float light[3], int *n);
/* Small machines that hover at (x, y, z), each with an eye of that color, from now on. */
void s3d_life_drones(int n, const float (*at)[3], const float *col);
/* Their little pictures, RGBA. */
const uint8_t *s3d_life_atlas(int *w, int *h);
#endif
