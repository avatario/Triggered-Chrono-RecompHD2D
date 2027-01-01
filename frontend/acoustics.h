/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * How a place sounds: the echo of its walls, and the rain outside them. It
 * is put on what goes to the speakers; the console doesn't know of it. */
#ifndef ACOUSTICS_H
#define ACOUSTICS_H
#include <stdint.h>

enum { ACOUSTICS_OPEN, ACOUSTICS_ROOM, ACOUSTICS_HALL, ACOUSTICS_CAVE, ACOUSTICS_METAL, ACOUSTICS_KINDS };
typedef struct {
    int on;        /* 0: as the console sounds */
    int kind;
    float rain;    /* 0-1: how hard it rains out there */
    float walls;   /* 0-1: how much lies between that and the ear */
    float flash;   /* 0-1: lightning, now: its thunder comes later */
    float size;    /* 0-1: a crawlway to a great hall */
    float way_out; /* 0-1: how near an opening is: the wind is heard in it */
} acoustics_place;

void acoustics_set(const acoustics_place *p);
/* n stereo samples at 48 kHz, in place. */
void acoustics_mix(int16_t *out, int n);
#endif
