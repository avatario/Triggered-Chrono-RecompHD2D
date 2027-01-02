/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What a fight's spells are made of, in the round (part of the 3D view;
 * scene3d_spell.c): the console's small pictures tell what there is, where,
 * how large and of what color; here it is a fire with depth, rings that go
 * round whoever they are at, balls and glints that circle them, each of what its move is of (ct_scene
 * .spell): water falls and wets the ground, ice is glass and cold, the dark
 * takes light, what heals only shines. */
#ifndef CT_SCENE3D_SPELL_H
#define CT_SCENE3D_SPELL_H
#include "scene3d.h"

/* What a spell leaves on the ground for a while, or takes from about it. */
enum { S3D_MARK_WET = 1, S3D_MARK_FROST, S3D_MARK_DARK, S3D_MARK_BURNT, S3D_MARK_HOLE };
typedef struct { int is; float x, y, z, r, amt, seed; } s3d_mark;
const s3d_mark *s3d_spell_marks(int *n);
/* How much of the place's light the dark has swallowed, 0 to 1. */
float s3d_spell_dark(void);
/* How much of a small thing at x is left beside a hole in the light: 0 in it, 1 well off. */
float s3d_spell_hides(const s3d_view *v, const float x[3]);
/* The third layer's picture in a fight (hd2d.c whole_px, NULL: none): fire in it
   and great ice are made here. 1: it is not to be drawn. */
int s3d_spell_picture(const ct_scene *s, const uint32_t *px);
/* The lights and darks the console cuts out of its picture (hd2d.c math_out,
   256x224): those made here are taken from it. 1: some were. */
int s3d_spell_shapes(const ct_scene *s, uint8_t *out);

/* A gate in a place's own scene, as the console cuts it out: black, or the one color col; screen px. */
void s3d_spell_gate(float x, float y, float w, float h, int black, const float col[3]);

/* This frame's pictures, before the sprites are built. */
void s3d_spell_look(const ct_scene *s);
/* Whether object k is made here: its sprites aren't drawn. */
int s3d_spell_takes(int k);
/* One frame on. v, stretch: as s3d_ice_step's. */
void s3d_spell_step(const ct_scene *s, const s3d_view *v, float stretch);
/* Its lights (what stands about throws a shadow from each), k from 0 until it returns 0. */
int s3d_spell_light(int k, float at[3], float col[3], float *amt, float *reach);
/* Triangles (drops.frag). Until the next call. */
const s3d_drop *s3d_spell_draw(const s3d_view *v, int *n);
#endif
