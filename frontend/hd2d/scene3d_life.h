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
/* The k-th solid thing that lies about in a sewer: x, y (map px), S3D_PALLET ..,
   turned how far, how deep it is in the water, its own number. 0: no more. */
enum { S3D_PALLET, S3D_PALLET_UP, S3D_PALLETS, S3D_CRATE, S3D_CARTON, S3D_CHAIR, S3D_TABLE, S3D_COUCH, S3D_DRAWERS, S3D_MATTRESS, S3D_THINGS };
int s3d_sewer_thing(const ct_scene *s, int k, float out[6]);
int s3d_sewer_stir(float ring[][4], int most, float wake[][4], int *n_wake);
const s3d_drop *s3d_life_draw(const s3d_view *v, const float light[3], int *n);
/* What is in a place's air this time: one thing at most, and often none. */
enum { AIR_CLEAR, AIR_MOTES, AIR_LEAVES, AIR_FOG, AIR_CLOUDS, AIR_STEAM, AIR_BREATH, AIR_FUMES, AIR_WISPS, AIR_MIST };
int s3d_air_now(void);
/* How much it is night here, 0-1: who is about changes with it. */
void s3d_life_hour(float night);
/* The wind, px a second to the east and the south: it turns, drops and blows in gusts. */
void s3d_wind(float w[2]);
/* Small machines that hover at (x, y, z), each with an eye of that color, from now on. */
void s3d_life_drones(int n, const float (*at)[3], const float *col);
/* Their little pictures, RGBA. */
const uint8_t *s3d_life_atlas(int *w, int *h);
#endif
