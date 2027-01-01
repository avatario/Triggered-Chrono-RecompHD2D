/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What boils (part of the 3D view; scene3d_pits.c): lava and pits of slime or
 * acid bubble and splash in their own color, volcanoes on a world map erupt.
 * Pictures only, as scene3d_life.h. */
#ifndef CT_SCENE3D_PITS_H
#define CT_SCENE3D_PITS_H
#include "scene3d.h"

/* One frame on; the arguments as s3d_life_step's, and the place as it is built. */
void s3d_pits_step(const ct_scene *s, const s3d_mesh *map, const float at[3], float reach, float (*seen)(float, float));
/* The light of lava that bursts, k from 0 until it returns 0. */
int s3d_pits_light(int k, float at[3], float col[3], float *amt, float *reach);
/* Fire that breaks out of the ground on a world map: its place, and how strong it is (0: none). */
float s3d_pits_fire(float at[3]);
/* Two triangles each (drops.frag). Until the next call. */
const s3d_drop *s3d_pits_draw(const s3d_view *v, int *n);
#endif
