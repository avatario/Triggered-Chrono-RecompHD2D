/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 3D diorama geometry from a scene description (runtime/module.h): the
 * map's tile layers stood up into floors, walls and roofs, and the
 * frame's sprites as billboards. CPU only; hd2d.c draws the result. Every
 * quad is one 8x8 tile of the console's own VRAM, which the renderer's
 * shaders decode as they draw, so nothing here holds pixels.
 *
 * World space: x is the map's x and z its y, in map pixels; y is height
 * above the floor. The game stores no heights, so they are inferred from
 * the cells (docs/HD2D.md, "Heights"): each column's runs of blocked or
 * overhead cells stand up from their south edge, as a wall up to hmax
 * cells high, and whatever is left of a run north of that lies flat on
 * top of it, as a roof. That keeps every tile where the original's
 * three-quarter view drew it (screen row = z - height). */
#ifndef CT_SCENE3D_H
#define CT_SCENE3D_H

#include <stdint.h>

#include "module.h"

/* s3d_vertex.tile: what a quad shows, packed for the shader. */
#define S3D_ADDR_MASK   0x7FFFu      /* VRAM word address of the 8x8 tile */
#define S3D_PAL_SHIFT   15           /* palette, 3 bits */
#define S3D_2BPP        (1u << 18)
#define S3D_OBJ         (1u << 19)   /* sprite palettes (CGRAM 128-255) */
#define S3D_NORMAL_SHIFT 20          /* 3 bits: S3D_N_* */
#define S3D_OF_MAP      (S3D_OBJ | S3D_2BPP)   /* a figure made of the map's own tiles (4 bpp, CGRAM 0-127) */
#define S3D_OPAQUE      (1u << 23)   /* color 0 shows the backdrop instead of nothing */
#define S3D_RAISED      (1u << 24)   /* stood up or lifted (not floor): casts shadows */
#define S3D_OVERHEAD    (1u << 25)   /* the original drew it over sprites */
#define S3D_PACKED      (1u << 26)   /* asset packs: bits 0-17 are an atlas entry (a whole
                                        picture: uv 0-8 spans it), not a VRAM tile */
#define S3D_ENTRY_MASK  0x3FFFFu
#define S3D_PART        (1u << 27)   /* bits 0-17 are a tile of ct_scene.part_chr, in its
                                        object's own colors (part_pal), not a VRAM tile */
#define S3D_SHINE       (1u << 28)   /* gives light: as bright as its colors in any dark */
#define S3D_BODY        (1u << 29)   /* a fighter without the effect drawn into its picture, */
#define S3D_HIT         (3u << 29)   /* (S3D_OBJ) struck: light bursts on it (neither of those two) */
#define S3D_MIXED       (1u << 29)   /* (not S3D_OBJ) a front tile the back one may be added to (uMix) */
#define S3D_EFFECT      (1u << 30)   /* and that effect alone (its colors from S3D_FX_COLOR) */
#define S3D_BACK        (1u << 30)   /* (not S3D_OBJ) of the back layer */
#define S3D_FX_COLOR    13
#define S3D_SUNK        (1u << 31)   /* (S3D_OBJ, in a fight) seen only in a hole in the place */
#define S3D_ALONE       (1u << 31)   /* always lit: nothing darkens it, not its own other half */
/* Bits 29-31 are free, for asset packs: a pack's sampling hook (the
   shader's tileTexel(), shaders/scene3d.frag) gets the whole value, so it
   can look a tile up by (VRAM address = character base + tile id * words
   per tile, palette) or by a flag of its own set from s3d_set_cell_hook. */
enum { S3D_N_UP, S3D_N_SOUTH, S3D_N_EAST, S3D_N_WEST, S3D_N_NORTH, S3D_N_SPRITE,
       S3D_N_TERRAIN,   /* the world map's ground: the normal from its height map;
                           elsewhere a model's curved face: from its own slope */
       S3D_N_WATER };   /* the world map's water: up, with a shimmer (with S3D_OBJ: an
                           entrance marker, drawn by the shader alone) */

typedef struct {
    float x, y, z;   /* world, map px */
    float u, v;      /* in the tile, 0-8 px, flips applied */
    uint32_t tile;
    float near;      /* px towards the eye it counts as for what hides what: it is
                        drawn where it is, over what stands less than that before it */
    float side, up;  /* a sprite's roundness: -1 to 1 across it, 0 to 1 up it (0, 0: flat) */
    float cell;      /* a sprite's tile in s3d_edges, 1..; 0: none */
} s3d_vertex;

typedef struct {
    s3d_vertex *v;
    uint32_t *idx;   /* 6 per quad */
    int nv, ni, cap;   /* cap: quads */
    int ni_floor;    /* indices before this are floor quads (no shadow casters) */
} s3d_mesh;

typedef struct {
    int hmax;        /* wall height cap, cells */
    float stretch;   /* sprite billboards' height per screen px (upright things
                        look shorter from above than the floor does) */
    int fx;          /* effects made of 3D things (else their own pictures) */
    int guess;       /* build maps without shapes tile by tile too (else by cells) */
    float tilt;      /* the camera's, from straight down (radians; 0: the usual) */
} s3d_params;

/* A fight's place has a hole in it where the map isn't shown: who is drawn
   under the map (priorities 0 and 1) is seen in the hole alone (S3D_SUNK). */
extern int s3d_hole;

void s3d_mesh_free(s3d_mesh *m);

/* The map's geometry: floor quads first (m->ni_floor), then the raised
   ones. Rebuild when the scene's map_generation changes. Returns the
   number of quads, or -1 out of memory. */
int s3d_build_map(const ct_scene *s, const s3d_params *p, s3d_mesh *m);
void s3d_reserve(s3d_mesh *map);   /* once, before the first map */

/* A vista (ct_scene.vista): where its picture's (x, y) is, and its camera's
   place to look at and tilt. */
void s3d_vista_point(const ct_scene *s, float x, float y, float out[3]);
void s3d_vista_view(const ct_scene *s, float cy, float at[3], float *tilt);

/* This frame's sprites: one quad per 8x8 piece of every visible OAM entry,
   standing at its object's foot point (entries no object owns stand at
   their own bottom edge). Returns the number of quads. */
/* How high the floor lies under object k, and at map px (x, y). */
float s3d_ground(const ct_scene *s, int k);
/* The top of object k's picture as last drawn: its height, and its depth (z). */
const float *s3d_top(int k);
/* What there is to see of the place (the map, or its area): the box around
   every tile of it that isn't black or the void, as far as they hang
   together with what the console shows now, map px. side: where its left and
   right side are painted from top to bottom right to the end of the map or
   its area (no room with a wall there), so that it can go on
   (-1: nowhere). 0: nothing yet. */
int s3d_content(const ct_scene *s, int box[4], int side[2]);
/* After s3d_content: where its ground goes on past its top edge (low: the one
   at its foot), drawn again that many px further up (down) so that it joins best; 0: it ends there (as
   a room does, which has walls at its sides too). */
/* The row (px) at which hills go on past the place's foot (0: they don't). */
int s3d_foot(void);
int s3d_again(const ct_scene *s, const int box[4], const int side[2], int low);
/* Who stands k-th in the last sprite mesh: its feet, half its width and its
   height, its part of the index list. 1: it is solid, 0: an effect or a
   light, -1: no more. */
/* The ground's own color (0-1, what the map draws there) about someone's feet at (x, z), y high; 0: there is none. */
int s3d_underfoot(const ct_scene *s, float x, float y, float z, float rgb[3]);
int s3d_stands_who(int k);   /* who that is, 1-63, as the edge texture's first channel says it (<< 2); 0: nobody known */
int s3d_stands(const s3d_mesh *m, int k, float at[3], float size[2], int *first, int *count);
float s3d_floor_at(const ct_scene *s, float x, float y);
int s3d_in_way(const ct_scene *s, float x, float y, float r);
int s3d_build_sprites(const ct_scene *s, const s3d_params *p, s3d_mesh *m);

/* Which pixels of this frame's sprites are the outer edge of the whole
   figure (its tiles know nothing of each other): S3D_EDGE_ROW tiles of 8x8
   a row, four bytes a pixel. 1: edge, 2: edge of something one or two pixels
   thin; then which way it faces, right and up (128: at who looks); then what
   it is (0: nothing, 1: matt, 2: metal, 3: gives light). Returns the rows of
   tiles in use. */
#define S3D_EDGE_ROW 64
#define S3D_FORM_MAX (256 * 256)   /* larger figures are flat */
/* A craft that is a map's own picture (the great plane, the time machine over
   the fire): S3D_CRAFT x S3D_CRAFT px of it, four bytes each as s3d_edges has
   them, but the first: in the shadow of another part of it. NULL: none. */
#define S3D_CRAFT 512
const uint8_t *s3d_craft(const ct_scene *s);
/* Shadows right under what floats, or is the map's own (as uFoot): x, y, z and
   how wide. 0 if there is no k-th. */
int s3d_cast(int k, float at[4]);
float s3d_awake(void);   /* how bright the eyes and lamps of a machine that came down are */
const uint8_t *s3d_edges(int *rows);
void s3d_edges_begin(void);
/* A figure: every pixel its tiles draw, on the console's screen, then its
   edge for each tile (numbered from 1; 0: no room). addr, hf, vf as the
   tile is drawn; from: colors from this on are not the figure's (16: all
   are). */
void s3d_figure_begin(void);
void s3d_figure_add(const uint16_t *chr, int mask, uint32_t addr, int x, int y, int hf, int vf, int from);
int s3d_figure_cell(int x, int y, int hf, int vf);
/* The colors of the pieces added next, and what they are
   (ct_scene_object.matter). */
void s3d_figure_look(const uint16_t *pal, uint32_t matter);

/* One textured quad: corner tl, then a step of 8 px along u (the tile's
   +x) and along v (its +y, downward in the image); tile is the packed
   S3D_* value (VRAM address, palette, normal, flags), hflip and vflip
   mirror the image. For the cell hook below and for the builders. */
void s3d_emit(s3d_mesh *m, const float tl[3], const float u[3], const float v[3],
              uint32_t tile, int hflip, int vflip);
/* The same with the four corners given (tl, tr, bl, br): a tile draped
   over uneven ground. Returns 0, or -1 out of memory. */
int s3d_emit_corners(s3d_mesh *m, float c[4][3], uint32_t tile, int hflip, int vflip);

/* Asset packs: a hook asked for every cell before the builder makes its
   quads (the field's and the world map's). It may emit its own with
   s3d_emit and return nonzero, and the cell's generated quads are skipped
   (on the field, the side walls it would give too). NULL (the default):
   none. */
typedef int (*s3d_cell_hook)(void *user, const ct_scene *s, int x, int y, s3d_mesh *m);
void s3d_set_cell_hook(s3d_cell_hook fn, void *user);

/* Asset packs: a whole picture for an object (a pose), asked for every
   object s3d_build_sprites draws. Returns nonzero with *out filled to draw
   the object as that one quad, standing where its OAM entries would; 0
   for its OAM entries as usual. */
typedef struct {
    uint32_t tile;     /* S3D_PACKED | atlas entry (the flags are added) */
    int x, y, w, h;    /* its rectangle on the console's screen, px */
    int hflip, vflip;
} s3d_sprite_image;
typedef int (*s3d_sprite_hook)(void *user, const ct_scene *s, int obj, s3d_sprite_image *out);
void s3d_set_sprite_hook(s3d_sprite_hook fn, void *user);

/* The color the map itself puts around its rooms (its top-left corner, when
   that is one plain tile). Returns 0 when there is none. */
int s3d_void_color(const ct_scene *s, uint16_t *color);
int s3d_around_color(const ct_scene *s, uint16_t *color);   /* the same, or as the void in it is */

/* The rooms a map keeps side by side in its void: label[128 * y + x] is
   tile (x, y)'s, 1.., 0 for the void and for what has no floor in it (it
   belongs to whatever is near). Rooms less than three tiles apart are one.
   Returns how many; 0: the map is one place. */
#define S3D_ROOM_TILES 128
#define S3D_ROOM_NEVER 255   /* pieces kept in the void to change the map with */
int s3d_rooms(const ct_scene *s, uint8_t *label);
extern int s3d_no_names;   /* the world map's names are drawn by someone else */
/* How to even out the seams in a landscape's art (scene3d_seams.h). */
int s3d_seams(const ct_scene *s, uint8_t *out);

/* What is ground and what lies open beside it, for the masonry under a
   room's edges: 1024 x 1024 map px, r 255 something is there, g 255 the
   void (only what hangs together with a whole tile of it: a black line in a
   floor is none), b how near to something, a 255. stone: the mean color of
   what is there. NULL: no void in it. */
/* Torches for halls that have no light of their own: where their walls have
   room for one, not near a lamp. Found again whenever asked; s3d_torch: the
   k-th one's flame, 0: no more. */
int s3d_find_torches(const ct_scene *s);
void s3d_heights(const ct_scene *s, float *lo, float *hi);   /* of its ground */
int s3d_find_crystals(const ct_scene *s);   /* instead, in a cave: clusters at the foot of its walls */
int s3d_torch(int k, float at[3]);
void s3d_no_torches(void);
/* The worn places of its floors: the scene's own, and broken ones (and old
   blood, where bloody) where there is room for them, always the same in the
   same place. out: x, y, reach, kind, seed; how many. */
int s3d_wear(const ct_scene *s, int bloody, float out[][5], int max);
/* In hills and caves: whether (x, y) is level ground, r px about it too. */
int s3d_level_floor(const ct_scene *s, float x, float y, float r);
/* Whether a wood goes on past that side of the map (then nothing else has to). */
int s3d_wood_side(int right);
/* Where a place's sand sinks away (x, y, reach), and its color; how many.
   s3d_below_map, asked before, holds which of its ground is sand: r 180. */
#define S3D_MAX_SINKS 6
int s3d_sinks(float sink[S3D_MAX_SINKS][3], float color[3]);
const uint8_t *s3d_below_map(const ct_scene *s, float stone[3]);

/* Whether map px (x, y) is in the void just south of a room's floor, where
   the game lets people walk (its walls hide their feet there; the 3D view
   has them stand on nothing). Not the way to an exit. */
int s3d_off_floor(const ct_scene *s, int x, int y);

/* Where the thing drawn at map px (x, y) stands in the last built map m:
   the point of the frontmost surface there. 0: none. */
int s3d_find_point(const s3d_mesh *m, float x, float y, float *pos);

/* The lamps, buttons and screens of its machines, those close together as one
   light (scene3d_panels.h): where, its color, how strong; for s3d_panel_on. */
#define S3D_PANELS 96
typedef struct { float at[3], c[3], amt; int layer, x, y; } s3d_panel;
int s3d_find_panels(const ct_scene *s, const s3d_mesh *map, s3d_panel *out, int max);
float s3d_panel_on(const ct_scene *s, const s3d_panel *p);
void s3d_find_forget(void);   /* the mesh s3d_build_map built last is another now */

/* The color (0-1) of what shines at map px (x, y) of a layer, off its
   bright pixels; returns how bright those are (0: out). */
float s3d_glow_at(const ct_scene *s, int layer, int x, int y, float *rgb);
/* What color the leaves of its trees and hedges are; 0: it has none. */
int s3d_leaf_color(const ct_scene *s, float *rgb);
int s3d_in_wood(void);   /* whether the map shown is a wood, with trunks */
float s3d_wood_light(void);   /* how light the leaves of the wood round the map are, 0-3 */
/* Whether trees are near map px (x, y). */
int s3d_leafy(const ct_scene *s, int x, int y);

/* How bright the art in the console's view is, black left out (0-1; < 0:
   nothing to tell by). */
float s3d_art_level(const ct_scene *s);

/* Effects (scene3d_fx.c), built by s3d_build_sprites into its mesh: begin,
   each object with an fx (1: done, its pictures aren't wanted) standing at
   z on a floor y high, end. Then the
   light they give, k from 0 until it returns 0. */
void s3d_fx_begin(const ct_scene *s);
int s3d_fx_object(const ct_scene *s, int k, float z, float y, float stretch);
void s3d_fx_spray(float x, float y, float z, float high);
void s3d_fx_end(void);
/* The water and the light in the air (drops.frag): two triangles each, towards a camera
   whose right and up these are. Until the next call. */
typedef struct {
    float x, y, z, u, v;   /* u, v: -1 to 1 across it */
    float amt, size, seed, kind;
    float r, g, b;
} s3d_drop;
const s3d_drop *s3d_fx_drops(const float right[3], const float up[3], int *n);
/* Who sees by light of its own (a machine): it goes out from its eyes, there,
   the way it faces, over the ground. k: which object. */
void s3d_fx_gaze(int k, float x, float y, float z, float dx, float dz, const float col[3], float amt);
int s3d_fx_aim(int k, float dir[3]);   /* whether s3d_fx_light's k-th shines one way only, and which */
void s3d_fx_shine(float x, float y, float z, const float col[3], float amt, float reach);
int s3d_fx_light(int k, float at[3], float col[3], float *reach);
/* Something heavy comes down at (x, z), half as wide as half: dust, sparks, a flash. */
void s3d_fx_land(float x, float y, float z, float half);
float s3d_fx_paint(int k);   /* how much it colors what it falls on */
int s3d_fx_gates(void);      /* open or waiting, this frame */
/* The map's own flames and lamps (scene3d_flames.h): find them (a few at a
   time; fresh: a new map), 1: s3d_flame_map changed. */
typedef struct {
    float at[3];             /* the foot of a flame, a lamp's middle */
    float w, h, col[3], on, seed;
    float px, py;            /* in the map's picture */
    float ground;            /* how high it is under it */
    uint8_t kind, there, seen;   /* CT_LAMP_* */
} s3d_flame;
int s3d_flames_step(const ct_scene *s, const s3d_mesh *map, int fresh);
const s3d_flame *s3d_flame_at(int k);   /* NULL: no more */
/* The map's tiles, CT_SCENE_STRIDE a row: which patch says what to show
   where the art has a flame (bits 0-9 layer 0's, 10-19 layer 1's, 0: none).
   Then the patches, 8 x 8 each: r, g, b, bit 24: a flame's pixel, bit 25:
   nothing at all, what is behind shows; bit 26: known. */
enum { S3D_FLAME_PATCHES = 1024, S3D_FLAME_WORDS = CT_SCENE_STRIDE * CT_SCENE_STRIDE + 64 * S3D_FLAME_PATCHES };
const uint32_t *s3d_flame_map(void);
/* Burn it, this frame. */
void s3d_fx_flame(const s3d_flame *f, float on, float stretch);
/* What the last built map's water does (scene3d_water.h), for each px of its
   picture: 1024 x 1024 x 4. NULL: it has none, nor had the one before. */
const uint8_t *s3d_water_map(const ct_scene *s);
/* A sewer's: how light what lies under it is (r), how far below its line at
   the wall (g: 255, 8 less each px; 0: no wall) and from any bank (b: the
   same), whether it is water (a). */
const uint8_t *s3d_sewer_map(const ct_scene *s);
int s3d_sewer_ready(const ct_scene *s);   /* (looked at, if it wasn't yet) */
float s3d_sewer_at(float x, float y);   /* px to the bank; -1: no water */
int s3d_sewer_spills(float at[][4], int most);   /* where pipes run into it */
float s3d_warm_water(void);   /* 0-1: how much of it has a color wood could have */
/* Plain pieces of its ground and rock (scene3d_terrain.h), 16 x 16
   tiles each, one under the other: as s3d_vertex.tile, flips in bits 30, 31.
   A landscape's s3d_vertex.cell says which its quad takes (1..), + 32 x the
   rock to take where it is steep. */
const uint32_t *s3d_plain_map(int *rows);
int s3d_is_water(int x, int y);   /* at map px (x, y): water, or a fall */

/* The color at map px (x, y) of its ground (BGR555), -1: none. */
int s3d_color_at(const ct_scene *s, int x, int y);
/* The k-th place where a room's wall ends at its top, k from 0: the corner
   there; returns which way the wall goes on (1 east, -1 west), 0: no more. */
int s3d_wall_corner(const ct_scene *s, int k, float at[3]);

/* The bright windows the last s3d_build_map found in the walls (a front's
   tiles that are nearly white): x0, x1, h0, h1, z of each, px. */
#define S3D_MAX_WINDOWS 64
int s3d_windows(float (*out)[5]);
int s3d_leaving(const ct_scene *s, int k);   /* object k is on stairs that lead out of sight */

/* The part of the map with pixels (map px), from the last s3d_build_map:
   the renderer keeps its camera from showing much beyond it. */
void s3d_map_bounds(int *x0, int *z0, int *x1, int *z1);

/* For tests and the renderer: the inferred height (px) of the top of the
   raised geometry over cell (x, z) of the world grid (16 px cells), from
   the last s3d_build_map. */
int s3d_height_at(int x, int z);

/* ---- the world map (CT_SCENE_WORLD), scene3d_world.c ----
   One copy of the (wrapping) map as a heightfield of 8 px tiles: water
   flat and lowest, walkable ground at 0, blocked ground raised by what
   its pixels look like (docs/HD2D.md, "The world map"). Floor quads
   first (m->ni_floor), then the raised ones. Rebuild when the scene's
   map_generation changes. Returns the number of quads, or -1. */
void s3d_world_warm(void);   /* before the first of them, where nobody waits */
int s3d_build_world(const ct_scene *s, s3d_mesh *m);
const uint8_t *s3d_world_shores(void);   /* its cells, 256 x 256, RGBA: how near the shore,
                                           how lively the water is, how frozen it is there, how near fire */

/* What s3d_build_world made of each cell, for tests and the docs. */
enum { S3D_W_FLOOR, S3D_W_WATER, S3D_W_SHORE, S3D_W_FOREST, S3D_W_MOUNTAIN, S3D_W_FLAT };
int s3d_world_class(int x, int y);
/* The ground's height (px) at world point (x, z), wrapping. */
float s3d_world_height(float x, float z);
/* 1: sand there, 2: bare dull ground; its color. */
int s3d_world_sand(float x, float z, float *rgb);
/* Where lava shows on it, k from 0 until it returns 0: its middle (the copy
   nearest to near_), how many cells of it. */
#define S3D_MAX_VENTS 24
int s3d_world_lava(float x, float z);   /* there, and all about it */
int s3d_world_vent(int k, const float near_[3], float at[3], float *size);
/* Its normals: w x h RGBA8 texels, one per tile corner (x, z) / 8,
   wrapping; rgb = normal * 0.5 + 0.5, a = 255. */
const uint8_t *s3d_world_normals(int *w, int *h);

/* The camera, for sprites that keep the console's pixel grid: eye, the
   point it looks at, unit right / up / forward, focal length in target
   px, the near plane's distance, the target size. */
typedef struct {
    float eye[3], at[3], right[3], up[3], fwd[3];
    float focal, near;
    int w, h;
    int ui_x, ui_w;   /* where the console's picture goes in it (captions); 0, 0: all of it */
} s3d_view;

/* This frame's world sprites, as billboards facing the camera: each
   object's pieces stand at its foot point on the ground, and are snapped
   so that one sprite pixel is a whole number of target pixels, on the
   target's pixel grid. Entries no object owns (captions) lie flat over
   the picture where the console drew them, at that same scale. With
   marks, a quad in the middle of each entrance (S3D_N_WATER | S3D_OBJ). Returns
   the number of quads. */
/* The height flyers go at over the world map, px (ct_scene.lift 1). */
#define S3D_FLIGHT 62.0f
/* The outline of the k-th flyer (ct_scene.flyer) as last built: 64 x 64 of
   0 / 255 into out (rows stride apart), its middle at (32, 32), and where it
   is; returns 0 where there is none. */
int s3d_flyer_form(int k, uint8_t *out, int stride, float at[4]);
int s3d_build_world_sprites(const ct_scene *s, const s3d_view *v, int marks, s3d_mesh *m);

/* The same steadiness for a room's: moves the corners of the objects the
   last s3d_build_sprites put in m so that their feet land on whole target
   pixels and every sprite pixel is the same whole number of them, near or
   far. They stay in their upright planes, so what hides what is as it was. */
void s3d_snap_sprites(const s3d_view *v, s3d_mesh *m);
/* Where the sprite pixel x right of and y above foot is for one who stands
   there, near_ px nearer the camera; returns how large such a pixel is. */
float s3d_sprite_place(const s3d_view *v, float stretch, const float foot[3], float x, float y, float near_, float out[3]);

#endif
