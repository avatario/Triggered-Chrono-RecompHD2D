/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The light of a place seen from its front (part of the 3D view;
 * scene3d_stage.c): daylight through a painted window, down to a round of
 * floor (ct_scene.window). A picture only. */
#ifndef CT_SCENE3D_STAGE_H
#define CT_SCENE3D_STAGE_H
#include "scene3d.h"

/* How bright the sun behind the window is now, 0.75 to 1. */
float s3d_stage_sun(float time);
/* Triangles (drops.frag). Until the next call. */
const s3d_drop *s3d_stage_draw(const ct_scene *s, float time, int *n);
#endif
