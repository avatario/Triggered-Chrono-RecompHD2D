/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Ice (part of the 3D view; scene3d_ice.c): a cluster of crystals that grows
 * around a fighter, holds, and breaks to pieces. A picture only, in the place
 * of the one the console paints over the screen. */
#ifndef CT_SCENE3D_ICE_H
#define CT_SCENE3D_ICE_H
#include "scene3d.h"

/* One frame on. who: the object it is around, -1: none; whole: 0 once it is
   to break; v: the camera; stretch:
   s3d_params'. */
void s3d_ice_step(const ct_scene *s, int who, int whole, const s3d_view *v, float stretch);
/* A glacier: crystals break out of the ground all about at, and stand for as
   long as this is called; then they burst. */
void s3d_ice_field(const ct_scene *s, const float at[3]);
/* Its light, k from 0 until it returns 0. */
int s3d_ice_light(int k, float at[3], float col[3], float *amt, float *reach);
/* Triangles, the farthest first (drops.frag). Until the next call. */
const s3d_drop *s3d_ice_draw(const s3d_view *v, int *n);
#endif
