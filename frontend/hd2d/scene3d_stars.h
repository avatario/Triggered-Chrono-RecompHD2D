/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The stars of a fight in the void (part of the 3D view; scene3d_stars.c):
 * eight-sided crystals of light in the colors of the night behind it. Each
 * has its place about the fight, out of its reach, wobbles there and lights it. */
#ifndef CT_SCENE3D_STARS_H
#define CT_SCENE3D_STARS_H
#include "scene3d.h"

/* One frame on. */
void s3d_stars_step(const ct_scene *s);
/* Their light, k from 0 until it returns 0. */
int s3d_stars_light(int k, float at[3], float col[3], float *amt, float *reach);
/* Triangles, the farthest first (drops.frag). Until the next call. */
const s3d_drop *s3d_stars_draw(const s3d_view *v, int *n);
#endif
