/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Lightning that arcs off a thing to the ground, and explosions (part of the
 * 3D view; scene3d_bolt.c): ct_scene.effect's. A picture only. */
#ifndef CT_SCENE3D_BOLT_H
#define CT_SCENE3D_BOLT_H
#include "scene3d.h"

/* One frame on. v, stretch: as s3d_ice_step's. */
void s3d_bolt_step(const ct_scene *s, const s3d_view *v, float stretch);
/* Its lights, k from 0 until it returns 0. */
int s3d_bolt_light(int k, float at[3], float col[3], float *amt, float *reach);
/* How bright it lights all there is (0: not at all), from where, its color. */
float s3d_bolt_flash(float from[3], float col[3]);
/* Triangles (drops.frag). Until the next call. */
const s3d_drop *s3d_bolt_draw(const s3d_view *v, int *n);
#endif
