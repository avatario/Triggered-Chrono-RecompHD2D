/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * port: the game's interface as real elements: its windows, text, gauges
 * and pointer are read off the tiles on the screen (module.h ct_ui_tile
 * says what each is) and drawn again at the screen's resolution, as glass
 * panels with a proper font, and the console's own are taken out of the
 * picture. What isn't known (icons, portraits) keeps its pixels, on the
 * panels.
 *
 * No SDL, no GL: the renderer draws the overlay (hd2d_set_text_overlay). */
#ifndef CT_HDUI_H
#define CT_HDUI_H

#include <stddef.h>
#include <stdint.h>

#include "module.h"
#include "sched.h"

/* The font: a TrueType file in memory (kept by the caller). 0, or -1. */
int hdui_set_font(const uint8_t *data, size_t n);
void hdui_set_opacity(int percent);   /* of the panels, 0-100 */
void hdui_set_names(int on);   /* the names of places on the world map too */
void hdui_set_mask(const uint8_t *mask);   /* 4: a pixel that is no interface; NULL: none such */

/* A console button's picture (size x size coverage) for "the A Button" in
   the game's text; NULL and *label: its name instead. b: 'A' 'B' 'X' 'Y'
   'L' 'R' 'S' (Start) 'E' (Select). */
typedef const uint8_t *(*hdui_button_fn)(int b, int *size, const char **label);
void hdui_set_buttons(hdui_button_fn fn);

typedef struct {
    int screen;                    /* CT_UI_*: SCENE: nothing to draw */
    const uint8_t *bgrx, *layers;  /* the picture without the interface */
    const uint8_t *rgba;           /* premultiplied, over console px x, y, cw, ch */
    int w, h;
    float x, y, cw, ch;
    unsigned gen;                  /* changes with the pixels */
    int names;               /* it has the name of a place on the world map: its sprites are not to be drawn */
} hdui_result;

/* One frame. scale: overlay texels per console pixel (1-10); extra: goes
   into deciding whether anything changed (the buttons' set). */
int hdui_frame(const sched_prov_px *prov, const sched_vmem *m, const uint8_t *bgrx,
               const uint8_t *layers, int brightness, int scale, unsigned extra, hdui_result *r);

#endif
