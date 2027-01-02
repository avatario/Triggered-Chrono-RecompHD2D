/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Game modules: a game's generated code built as a shared library on the
 * user's machine from their own ROM, loaded by an engine that ships with
 * no game code at all. The module exports one function, ct_module_get,
 * describing its tables; everything else it calls (bus, scheduler,
 * interpreter) it takes from the engine. */
#ifndef CT_MODULE_H
#define CT_MODULE_H

#include <stddef.h>
#include <stdint.h>

#include "cpu.h"
#include "func_table.h"
#include "rumble.h"

/* Bump when CPU, the table entry layouts, or what generated code expects
   of the engine change. The ops.h helpers are compiled into the module, so
   a change to what they do counts too: 2 is decimal-mode ADC/SBC (a module
   built for 1 stops on the first ADC/SBC run with D=1); 3 is a compiled
   callee that comes back elsewhere handing the caller's rest to the
   executor (ops.h cpu_return_ok) instead of stopping, and a jump table
   index past the recorded entries read from the bus and dispatched; 4 is
   the scene export (ct_module_info.scene and scene_size, ct_scene); 5 is
   game patches (funcs.toml `patch`) and the players API they call
   (sched.h); 6 is the preferences API patches call (sched_pref: a module
   with the always-run patches needs it from the engine), and save
   states record it (savestate.h); 7 is the world map scene
   (CT_SCENE_WORLD and ct_scene's overlay fields); 8 is simulated rumble
   (rumble.h: the rumble_event API patches call, and the frame hook
   ct_module_info.rumble); 9 is the music and text exports
   (ct_music_hooks, ct_text: audio packs and HD text). */
#define CT_MODULE_ABI 10

/* Weather painted on a layer, for a view that has the air itself. */
enum { CT_VAPOR_NONE, CT_VAPOR_CLOUDS, CT_VAPOR_MIST,
       CT_VAPOR_SNOW, CT_VAPOR_RAIN,
       CT_VAPOR_LIGHTS };   /* no weather: strings of little lamps, a pixel each */

/* ---- the scene: what the game is showing, for renderers (docs/SCENE.md) ----
   A module may describe its current view as a map of cells, tile layers
   and objects, so that a renderer can rebuild it in 3D (frontend/hd2d).
   The module fills a ct_scene from the game's memory once per frame, at
   the frame edge; the engine adds the console's state (VRAM, CGRAM, OAM)
   and never reads game memory itself. Everything is in the console's own
   formats, so nothing here belongs to one game. */
#define CT_SCENE_LAYERS      3
#define CT_SCENE_MAX_CELLS   64                        /* map side, in cells */
#define CT_SCENE_STRIDE      (2 * CT_SCENE_MAX_CELLS)  /* tilemap row, in 8x8 tiles */
/* CT_SCENE_WORLD: cells of 8 px (one tile each), map side at most this,
   which is also the row stride of its cells and tilemaps. */
#define CT_SCENE_WORLD_STRIDE 256
#define CT_SCENE_MAX_OBJECTS 64
#define CT_SCENE_MAX_PIECES  32
#define CT_SCENE_MAX_PARTS   12   /* 16x16 parts of an object drawn whole (object.part) */
#define CT_SCENE_PART_WORDS  (CT_SCENE_MAX_PARTS * 4 * 16)   /* part_chr words per object */

enum {                       /* ct_scene.mode */
    CT_SCENE_OTHER = 0,      /* not a map view (battle, menu, world map, title...): draw it flat */
    CT_SCENE_FIELD = 1,      /* a map view, as the cells, layers and objects describe it */
    CT_SCENE_WORLD = 2,      /* an overworld: a big map of 8 px cells, maybe wrapping, seen
                                from above; layers 0 and 1 are its tiles, layer 2 an overlay
                                (clouds) with its own scroll (overlay_*) */
};

enum {                       /* ct_scene_cell.cls: what the cell is to walk on */
    CT_CELL_UNKNOWN = 0,
    CT_CELL_FLOOR,           /* walkable */
    CT_CELL_SOLID,           /* blocked */
    CT_CELL_WALLISH,         /* partly blocked (corners, diagonal edges) */
    CT_CELL_WATER,
    CT_CELL_STAIRS,          /* stairs and ramps between levels */
    /* Blocked, and what stands there (CT_SCENE_WORLD; a module that can't
       tell leaves CT_CELL_SOLID and the renderer guesses from the pixels). */
    CT_CELL_MOUNTAIN,
    CT_CELL_FOREST,
    CT_CELL_SHORE,           /* the band between land and water, cliffs */
    CT_CELL_FLAT,            /* blocked, but lies flat (fences, signs, a town's floor) */
};
enum {                       /* ct_scene_cell.flags */
    CT_CELL_OVERHEAD = 1 << 0,   /* some of its tiles draw over sprites (roofs, canopies) */
    CT_CELL_EVENT    = 1 << 1,   /* an exit, or stepping on it starts an event */
    CT_CELL_COVER    = 1 << 2,   /* walkable; the walker draws partly hidden (tall grass, woods) */
    CT_CELL_BUBBLES  = 1 << 3,   /* a pit of slime or acid */
    CT_CELL_TALL     = 1 << 4,   /* the front of a statue or pillar, however high it is: none of it lies flat */
    CT_CELL_CAP      = 1 << 5,   /* the far edge of its top: up there too, and with no side under it */
};
typedef struct {
    uint8_t cls;             /* CT_CELL_* class */
    uint8_t flags;           /* CT_CELL_OVERHEAD ... */
    uint8_t plane;           /* walk level the game keeps for it (0: unknown) */
    uint8_t raw;             /* the game's own class value, for debugging */
} ct_scene_cell;

/* What a tile shows, for the 3D view: which way its surface faces. From
   the south, a thing's pictures run up: its front, then its top. */
#define CT_SHAPE_AUTO     '.'   /* not said: a wall where blocked, else floor */
#define CT_SHAPE_FLOOR    '_'
#define CT_SHAPE_FRONT    'f'   /* faces the camera, on whatever is below it */
#define CT_SHAPE_FOOT     'F'   /* the same, and its bottom edge is on the floor */
#define CT_SHAPE_TOP      't'   /* lies flat at the height reached below it */
#define CT_SHAPE_SLOPE    's'   /* leans back at 45 degrees: a roof, a treetop */
#define CT_SHAPE_ROUND    'r'   /* the same, of a round or hanging thing: no side walls */
#define CT_SHAPE_LEAVES   'T'   /* a hedge or treetops: '4', on what either layer has below */
#define CT_SHAPE_TRUNKS   'W'   /* the same up to 48 px */
/* A round tent, 64 px wide: its cloth, and the dark inside of it that shows
   through its opening. Built as a model, not tile by tile. */
#define CT_SHAPE_TENT     'R'
#define CT_SHAPE_INSIDE   'I'
/* A post 16 px high and 8 px wide: its top, and the upper and lower half
   of its front, each at its own height whatever is drawn below it. */
#define CT_SHAPE_POST     'P'
#define CT_SHAPE_POST_UP  'U'
#define CT_SHAPE_POST_LOW 'L'
/* 'A' to 'D': a front whose lower edge hangs at 1 to 4 times 8 px (the
   lintel of an opening) */
/* '1' to '9': a front up to that many times 8 px, then a top (a wall seen
   from above, running north) */
/* A thing that stands free, all of it in one upright plane over its lowest
   row, and is solid: thin (7 px), as thick as a wall (10 px), or a base. */
#define CT_SHAPE_THIN     'O'
#define CT_SHAPE_THICK    'M'
#define CT_SHAPE_BASE     'N'
#define CT_SHAPE_BED      'b'   /* a top that people lie on */
#define CT_SHAPE_CUTOUT   'c'   /* a small thing standing up on what the other layer shows */
#define CT_SHAPE_ROOTED   'i'   /* a cutout drawn with the bright ground about it: that stays down, what is brown stands */
#define CT_SHAPE_CROWN    'Y'   /* a cutout, the lower edge of a treetop: what begins below it is another tree, unless it is the trunk */
#define CT_SHAPE_BALL     'o'   /* all four of a 16 x 16 cell: a round thing on the floor, its picture bent over it */
#define CT_SHAPE_DECAL    'd'   /* lies on, or hangs at, what the other layer shows */
/* Solid out of their own picture: a round thing (a pot, a barrel) in one column of
   cells, its outline turned about its middle; it ends at the next FOOT (WIDE: of any
   width, all that touches); and a flat one (a book, a plate) some px thick. */
#define CT_SHAPE_TURNED   'V'
#define CT_SHAPE_TURNED_FOOT 'G'
#define CT_SHAPE_TURNED_WIDE 'X'
#define CT_SHAPE_SLAB     'J'
#define CT_SHAPE_CHAIR    'H'   /* a house's chair seen from its side: the one that faces us, turned (its 16 x 32 px) */
/* On the back layer: far down under the place, seen past its edges and through its gaps. */
#define CT_SHAPE_BELOW    'E'
#define CT_SHAPE_STAIRS   'S'   /* floor: stairs, up to the north */
#define CT_SHAPE_RAIL     '/'   /* a banister beside stairs; elsewhere '2' */
/* A tileset with these is a landscape (frontend/hd2d/scene3d_terrain.h): */
#define CT_SHAPE_ROCK     'x'   /* a rock face */
#define CT_SHAPE_FALL     'v'   /* falling water, and the wet rock behind it */
#define CT_SHAPE_WATER    '~'
#define CT_SHAPE_SKY      'y'   /* a painted sky: 'f', but nothing shades it */
#define CT_SHAPE_EDGE     'e'   /* floor, but beside a wall it stands up with it (an outline) */
/* The dark between rooms and its rim: 't', all of a piece, where it is the
   top of something solid (only floor about it); '_' where it is the outside. */
#define CT_SHAPE_MASS     'K'
#define CT_SHAPE_RIM      'k'   /* its rim along the head of a wall: 't' either way */

typedef struct {
    uint8_t present;
    uint8_t bpp;             /* bits per pixel of its tiles: 2 or 4 */
    uint16_t chr_base;       /* VRAM word address of tile 0 */
    uint16_t pal_base;       /* CGRAM index of palette 0 */
    /* (2 map_w) x (2 map_h) BG tilemap words, row stride CT_SCENE_STRIDE:
       tile 0-9, palette 10-12, priority 13 (over sprites), h flip 14,
       v flip 15. The module's memory, valid until its next fill.
       CT_SCENE_WORLD: map_w x map_h words (cell = tile), row stride
       CT_SCENE_WORLD_STRIDE; the overlay (layer 2): overlay_w x
       overlay_h, the same stride. */
    const uint16_t *tiles;
    /* Optional (ABI 10, layers 0 and 1): what each tile shows, one letter
       per tile, as `tiles`: CT_SHAPE_* on the field; on the world map H
       houses, C a castle, D a dome, T a tree, . nothing. NULL: unknown. */
    const char *shapes;
} ct_scene_layer;

/* A light put there by hand, for a place whose picture has none a view could
   find by itself (ct_scene_lamp). */
typedef struct {
    uint16_t map;
    int16_t x, y, h;         /* what it is above, map px, and how far up */
    uint8_t r, g, b;
    uint8_t amt;             /* 100: as bright as a lamp */
    int16_t reach;           /* px */
    uint8_t way;             /* CT_LIGHT_* */
} ct_scene_light;
enum { CT_LIGHT_STEADY, CT_LIGHT_FLAME, CT_LIGHT_PULSE, CT_LIGHT_ALARM /* turns */, CT_LIGHT_FAULTY /* goes out now and then */,
       /* and with the thing itself, that the picture has not: */
       CT_LIGHT_BARREL /* a fire in one */, CT_LIGHT_SCONCE, CT_LIGHT_MANHOLE /* the moon through it; reach: its beam, twice as wide */ };

/* Where a place painted as one picture stands out of its plane, px: what is
   bright in it this high at most. */
typedef struct {
    int16_t x0, y0, x1, y1;
    int16_t flat_x, flat_y, flat_w, flat_h;   /* but for an oval of ground in it: its middle, its half width and height */
    int16_t high;
    int16_t deep;              /* a funnel this deep about (flat_x, flat_y), as wide as flat_w, flat_h; 0 none */
    int16_t round;             /* it stays flat, but takes the light like a tower bowed this much; 0 no */
} ct_scene_relief;

/* What the years (and worse) have done to a place's floor. */
typedef struct {
    uint16_t map;
    int16_t x, y, reach;     /* map px */
    uint8_t kind;            /* CT_WEAR_* */
} ct_scene_wear;
enum { CT_WEAR_FLOOD = 1, CT_WEAR_BROKEN, CT_WEAR_BLOOD };

/* A chest: the map has it as one 16 x 16 picture, its lid over its front. */
#define CT_SCENE_MAX_CHESTS 24
typedef struct {
    int16_t x, y;            /* its picture's top left, map px */
    uint8_t open;
    uint8_t seam;            /* the row of the picture its front begins at */
    uint8_t dark;            /* and, open, a row that is all its dark inside */
    uint16_t pic[4], shut[4];   /* tilemap words TL TR BL BR: as it is now, and closed */
} ct_scene_chest;

typedef struct {
    int32_t x, y;            /* map position of its foot point, px */
    int16_t z;               /* height above its floor, px (0: unknown); CT_SCENE_WORLD: below 0, it floats that high */
    uint8_t facing;          /* 0 up, 1 down, 2 left, 3 right, 0xFF unknown */
    uint8_t n_pieces;
    uint8_t piece[CT_SCENE_MAX_PIECES];   /* the OAM entries (0-127) drawing it */
    /* The object's whole picture, for one the console's screen cuts off or
       doesn't show: used in place of its OAM entries when n_parts > 0. Part
       j is 16x16 at (dx, dy) from the foot point; its four 8x8 tiles (TL TR
       BL BR) are ct_scene.part_chr tiles 4j.. of this object. */
    uint8_t n_parts;
    struct {
        int8_t dx, dy;
        uint8_t prio;        /* as an OAM entry's priority, 0-3 */
    } part[CT_SCENE_MAX_PARTS];
    uint8_t fx;              /* CT_FX_*: an effect, not a thing */
    uint8_t form;            /* CT_FORM_*: a thing that can be made solid */
    uint8_t fx_step;         /* which picture of its animation shows */
    uint8_t hit;             /* struck: its pieces in the flash's colors (set 4) are this set, 1 + 0-7,
                                and light bursts on it */
    uint8_t top;     /* a number: before everything, whoever it is over */
    uint8_t lights;          /* CT_FX_SHINE: its light falls on what is around it */
    uint8_t party;           /* one of the player's own characters */
    uint16_t eyes;           /* a machine's: which of its 16 colors are its eyes and lamps, a bit each */
    uint32_t matter;         /* what its 16 colors are, two bits each: 0 matt, 1 metal, 2 gives light, 3 glossy */
} ct_scene_object;

enum { CT_FORM_NONE, CT_FORM_HEAD /* an axe's, hung up */, CT_FORM_CHAIN /* what it hangs on */,
       CT_FORM_ROUND /* a ball, a bell */, CT_FORM_BARREL /* round, seen from above */, CT_FORM_GEM /* of six sides */, CT_FORM_SPIRE /* of four */,
       CT_FORM_SLAB /* a plate, as thick as a stone */, CT_FORM_BOX, CT_FORM_FLAT /* part of the floor */ };

/* What an effect's object shows, for a view that can do better than its
   pictures. */
enum { CT_FX_NONE, CT_FX_BOLT, CT_FX_SHINE,   /* its own pictures, giving light (sparkles, lightning) */
       CT_FX_ORB, CT_FX_GATE, CT_FX_GATE_LOW,   /* a small time gate; a big one, its lower half */
       CT_FX_FLAME, CT_FX_FIRE, CT_FX_BLAST, CT_FX_BLAST_BIG, CT_FX_ROCKET, CT_FX_ROCKET_GOLD,
       CT_FX_SPLASH, CT_FX_SPARKS /* iron on stone: its own picture, and what flies off */ };

/* A map that is one picture of something tall, from its front, with the ground
   before it: the solids it is a picture of (layer 0), both sides of its middle
   alike, and its sky (layer 1). All in map px; depths from the line where the
   ground begins, towards whoever looks. */
enum {
    CT_SOLID_FLAT,    /* a front, out px before that line */
    CT_SOLID_ROUND,   /* a drum: its axis at out, as deep as wide times deep */
    CT_SOLID_SWEPT,   /* wings: back from out, by deep per px */
    CT_SOLID_DENT     /* a front set into the others */
};
typedef struct {
    uint8_t kind, outline;   /* outline: no wider than the picture there */
    uint8_t on;              /* it goes on past the picture's sides */
    int16_t y0, y1;          /* rows */
    float x0, x1;            /* how far to either side of the middle, at the first row and the last */
    float r0, r1;            /* half as wide */
    float out, deep;
    int16_t base;            /* the row it stands on; 0: foot */
} ct_scene_solid;
typedef struct {
    int16_t mid, foot, end;  /* the middle; the ground's first row, and past its last */
    int16_t sky0, sky1;      /* the sky's rows */
    int16_t look;            /* the row in the middle of the screen at the top of the climb */
    uint16_t n_parts;
    const ct_scene_solid *part;
} ct_scene_vista;

/* Something in the map's picture that gives light: a torch, a hearth, a lamp. */
enum { CT_LAMP_LIGHT,        /* its light only: the picture is right as it is */
       CT_LAMP_FIRE, CT_LAMP_CANDLES,   /* a fire; small flames, each by itself */
       CT_LAMP_GLOW,         /* a lamp: soft, with a glow about it */
       CT_LAMP_PIT };        /* embers on the ground: a fire stands on them */
typedef struct {
    int16_t x, y;            /* the flame's middle, map px */
    uint8_t layer;           /* whose tiles show it (its color is read off them) */
    uint8_t reach;           /* how far it lights, px */
    uint8_t flicker;         /* 1: a flame, 0: steady */
    uint8_t kind;            /* CT_LAMP_*: what a view with depth puts in its picture's place */
    uint8_t half;            /* it is no wider than this to each side, px: the ground about it
                                is painted in its colors (0: as far as it looks like one) */
} ct_scene_lamp;
#define CT_SCENE_MAX_LAMPS 128

/* The kind of place, for the colors of its light. */
enum { CT_SPELL_BOLT = 1, CT_SPELL_DARK = 2, CT_SPELL_WATER = 4, CT_SPELL_FIRE = 8, CT_SPELL_ICE = 16,
       CT_SPELL_MEND = 32,        /* heals, wakes, wards */
       CT_SPELL_MIND = 64,        /* waves that lull */
       CT_SPELL_RAY = 128 };      /* a beam of light */
enum { CT_MOOD_PLAIN, CT_MOOD_DAY, CT_MOOD_NIGHT, CT_MOOD_HOME, CT_MOOD_STONE, CT_MOOD_CAVE,
       CT_MOOD_MACHINE, CT_MOOD_HOT, CT_MOOD_GLOOM, CT_MOOD_COUNT };

/* What lives in a place, or blows about there: pictures only, for a view
   that can show them; the game knows nothing of them. */
enum { CT_LIFE_FLOCKS = 1 << 0,        /* birds passing over */
       CT_LIFE_PTEROS = 1 << 1,        /* larger ones with no feathers */
       CT_LIFE_BATS = 1 << 2, CT_LIFE_BUTTERFLIES = 1 << 3, CT_LIFE_FIREFLIES = 1 << 4,
       CT_LIFE_BIRDS = 1 << 5,         /* small ones on the ground, that fly off */
       CT_LIFE_MICE = 1 << 6, CT_LIFE_CRAWLERS = 1 << 7, CT_LIFE_SPIDERS = 1 << 8,
       CT_LIFE_DRIPS = 1 << 9,         /* water from the roof */
       CT_LIFE_FISH = 1 << 10, CT_LIFE_LEAPERS = 1 << 11,   /* in pools; out at sea */
       CT_LIFE_LEAVES = 1 << 12, CT_LIFE_RED_LEAVES = 1 << 13, CT_LIFE_DUST = 1 << 14,
       CT_LIFE_ASH = 1 << 15, CT_LIFE_SNOW = 1 << 16,
       CT_LIFE_STORM = 1 << 17,        /* lightning, far off */
       CT_LIFE_DINOSAURS = 1 << 18,    /* large and small, over open land; one at sea */
       CT_LIFE_SPORES = 1 << 19,       /* in a cave's air */
       CT_LIFE_STEAM = 1 << 20, CT_LIFE_COLD = 1 << 21,     /* out of old pipes; so cold that one's breath shows */
       CT_LIFE_FUMES = 1 << 22, CT_LIFE_WISPS = 1 << 23, CT_LIFE_HUMID = 1 << 24,   /* warm and wet: mist */
       CT_LIFE_WOODS = 1 << 25 /* a forest's own air */ };  /* bad places: what rises there, and what drifts about */
/* What grows and lies about in a place, and the small animals on its floor:
   for a view with depth, pictures only, as above. */
enum { CT_FLORA_TUFTS = 1 << 0, CT_FLORA_FLOWERS = 1 << 1, CT_FLORA_FERNS = 1 << 2, CT_FLORA_SHROOMS = 1 << 3,
       CT_FLORA_GLOWCAPS = 1 << 4,     /* mushrooms that shine */
       CT_FLORA_LITTER = 1 << 5,       /* a few fallen leaves, where its trees have some */
       CT_FLORA_PEBBLES = 1 << 6, CT_FLORA_RUBBLE = 1 << 7, CT_FLORA_BONES = 1 << 8,
       CT_FLORA_ROOTS = 1 << 9,        /* hanging down its walls */
       CT_FLORA_STORY = 1 << 10 };     /* what those before one have left: a dead fire, a journal, old stone, great bones */
enum { CT_WILD_SCORPIONS = 1 << 0, CT_WILD_RATS = 1 << 1, CT_WILD_SLIMES = 1 << 2, CT_WILD_BOTS = 1 << 3,
       CT_WILD_LIZARDS = 1 << 4, CT_WILD_FROGS = 1 << 5, CT_WILD_DRAGONFLIES = 1 << 6, CT_WILD_ROACHES = 1 << 7,
       CT_WILD_SPIDERS = 1 << 8, CT_WILD_HARES = 1 << 9, CT_WILD_FOXES = 1 << 10,
       CT_WILD_ANTS = 1 << 11, CT_WILD_GRUBS = 1 << 12, CT_WILD_GNATS = 1 << 13,   /* gnats: over wet ground */
       CT_WILD_OWLS = 1 << 16 };       /* they come for rats and hares */

/* The air over a world map: how each age feels. Where it is frozen or hot the
   view sees for itself. */
enum { CT_CLIMATE_NONE, CT_CLIMATE_FAIR, CT_CLIMATE_MISTY, CT_CLIMATE_RUINED, CT_CLIMATE_PRIMEVAL,
       CT_CLIMATE_FROZEN, CT_CLIMATE_ENCHANTED, CT_CLIMATE_DOOMED };

#define CT_SCENE_MAX_FLYERS 4
typedef struct {
    /* Filled by the module. With mode OTHER nothing else need be. */
    uint8_t mode;            /* CT_SCENE_FIELD, CT_SCENE_WORLD or CT_SCENE_OTHER */
    uint8_t player;          /* index in object[] of the character the player moves, 0xFF none */
    uint8_t cell_px;         /* cell size in px (16: 2x2 tiles) */
    uint8_t n_objects;
    uint16_t map_w, map_h;   /* in cells, at most CT_SCENE_MAX_CELLS (world: _WORLD_STRIDE) */
    uint32_t map_id;         /* the game's own id for the map */
    uint32_t map_generation; /* changes whenever the map's cells or tiles do */
    int32_t camera_x, camera_y;           /* map px at the screen's top-left */
    ct_scene_layer layer[CT_SCENE_LAYERS];   /* front to back: 0 draws over 1 */
    const ct_scene_cell *cells;           /* map_w x map_h, row stride CT_SCENE_MAX_CELLS
                                             (world: CT_SCENE_WORLD_STRIDE) */
    ct_scene_object object[CT_SCENE_MAX_OBJECTS];
    const uint16_t *part_chr;    /* CT_SCENE_PART_WORDS per object: 4 bpp tiles, as in VRAM */
    const uint16_t *part_pal;    /* 16 BGR555 colors per object */
    /* Filled by the engine (ct_scene_capture): the console's state at the
       frame edge, which the module's description refers to. */
    const uint16_t *vram;    /* 32768 words */
    const uint16_t *cgram;   /* 256 BGR555 colors */
    const uint16_t *oam;     /* 272 words, the console's layout: 2 per entry, then the
                                16 words of size and x bit 8 */
    uint16_t obj_chr[2];     /* VRAM word address of OBJ tiles 0 and 256 */
    uint8_t obj_size[2];     /* small and large OBJ size, px */
    uint8_t brightness;      /* 0-15; 0 also in forced blank */
    uint8_t iris;            /* the radius of a round window cut in both layers (px), 0: none:
                                it shows the sprites the console draws behind them */
    /* Filled by the module, CT_SCENE_WORLD only (ABI 7); overlay_w to
       overlay_y also with CT_SCENE_FIELD (ABI 10), where the console's
       color math says how layer 2 is blended. */
    uint8_t wrap;            /* the map wraps at both edges */
    uint8_t overlay_blend;   /* layer 2 is added at this many sixteenths over the rest
                                (8: half-add); 0: no overlay */
    uint16_t overlay_w, overlay_h;     /* layer 2's tilemap, in tiles; it repeats */
    int32_t overlay_x, overlay_y;      /* its scroll: overlay px at the screen's top-left */
    uint8_t sky;             /* CT_SCENE_FIELD: under the open sky (clouds' shadows, the sun) */
    uint8_t water;           /* CT_SCENE_FIELD: its blue floor tiles are water; 2: the nearly black ones too */
    uint8_t mood;            /* CT_SCENE_FIELD: CT_MOOD_* */
    uint8_t battle;          /* CT_SCENE_FIELD: a fight on the map */
    uint8_t vapor;           /* CT_SCENE_FIELD: what its third layer's picture is of: CT_VAPOR_* */
    uint16_t n_lamps;        /* CT_SCENE_FIELD */
    const ct_scene_lamp *lamp;
    const ct_scene_vista *vista;   /* CT_SCENE_FIELD: what the map is a picture of; NULL: a place like any other */
    uint32_t life;           /* CT_LIFE_*, and CT_SCENE_WORLD too */
    uint32_t flora, wild;    /* CT_SCENE_FIELD: CT_FLORA_*, CT_WILD_* */
    /* CT_SCENE_WORLD: what is in the air. Its object's x, y is the place on
       the ground below it; the flat shadow the console draws there is among
       sprite_off (a bit per OAM entry), for a view that casts its own. */
    uint32_t sprite_off[4];
    uint8_t n_flyers;
    uint8_t flyer[CT_SCENE_MAX_FLYERS];   /* index in object[] */
    float lift;              /* how far up they are: 0 on the ground, 1 up */
    uint8_t climate;         /* CT_CLIMATE_*, over a world map */
    uint8_t lava;            /* CT_SCENE_FIELD: its orange ground is molten */
    int16_t area[4];         /* CT_SCENE_FIELD: what the camera may show of the map now, px:
                                left, top, right, bottom (right 0: unknown). A map can hold
                                several places side by side. */
    /* CT_SCENE_FIELD: the map's back layer, where it is a picture of its own
       behind the place: smaller than the map, it repeats and scrolls by
       itself. layer[1] isn't present then. */
    const uint16_t *back_tiles;   /* as layer[].tiles; NULL: none */
    uint16_t back_w, back_h;      /* tiles */
    uint16_t back_chr;
    uint8_t back_still;           /* (the frontend) it has never moved here: no repeating pattern */
    uint8_t lifeless;             /* in flight, in space or out of the world: nothing lives or grows there, no weather comes */
    uint8_t cabin;                /* a craft from above, open: who is aboard lies under its hull, seen through the hole in it */
    int16_t view_to;         /* lava: what stands below this row belongs to the next view (0: none) */
    uint8_t once_to;              /* down to which row (px) the whole picture isn't repeated at its sides (one moon); 0: it all is */
    int16_t once[4];              /* what the front layer has in here (px: left, top, right, bottom) is there once, not at the repeated sides too */
    uint8_t front_once;           /* its front layer is a thing before the rest: not repeated where that goes on at the sides */
    int16_t prism[5];             /* CT_SCENE_FIELD: a hollow pyramid of light stands there: its base's
                                     left, back, right, front, px on the map, its height (0: none) */
    uint8_t back_rim;             /* (how bright its rim is) */
    int16_t back_disc[3];         /* a black sun before it: its middle on the screen and its radius, px (0: none) */
    uint8_t front_loose;          /* CT_SCENE_FIELD: the front layer moves by itself over a place
                                     that stands still (a machine coming down): layer[0] isn't
                                     present, its tiles are a figure of its own */
    int32_t front_x, front_y;     /* where its tile (0, 0) is now, map px */
    int16_t front_land;           /* front_y once it is down (0: it stands where it is) */
    int32_t back_x, back_y;       /* its px at the screen's top-left (the frontend finds them) */
    uint8_t fill_view;       /* a thing seen from the front, as wide as the console's picture and no
                                more: in a wide view it is made wider (final.frag uFill) */
    uint8_t front;           /* CT_SCENE_FIELD: the whole place is painted as seen from the front
                                (a stage): looked at straight, sharp all over, people flat on it;
                                2: one whole picture, framed as the console does */
    uint8_t afar;            /* CT_SCENE_FIELD: looked at from this much further off, percent */
    int8_t south;            /* ... and this many px further down the map */
    uint8_t ice;             /* CT_SCENE_FIELD: the picture a fight paints on the third layer, if it does,
                                is of ice around one of them: 1, 2: it is going */
    uint8_t spell;           /* CT_SCENE_FIELD: what the move being made in a fight is of: CT_SPELL_*,
                                several for one made of two; 0: none, or only muscle */
    uint8_t spell_by;        /* ... and the object that makes it, 0xFF: none */
    /* CT_SCENE_WORLD: fire breaks out of the ground here (map px; its width,
       0: none), and what it throws up: px from there, to the right and up. */
    int16_t erupt_x, erupt_y, erupt_w;
    uint16_t n_thrown;
    struct { int16_t x, up, size; } thrown[24];
    /* CT_SCENE_FIELD: what bursts, strikes or freezes now, on the console's
       screen, for a view that makes its own; its sprites are in sprite_gone
       (a bit per OAM entry), not to be drawn, and in no object. */
    uint32_t sprite_gone[4];
    int16_t moved_x[CT_SCENE_MAX_OBJECTS];   /* CT_SCENE_WORLD: object[]'s pieces are this far left of where it is */
    uint8_t flying;          /* CT_SCENE_FIELD: the place is in the air: clouds behind it lie far below */
    uint8_t sky_art;         /* 1 + the palette all of a floating land's sky and clouds are painted in, 0: none */
    uint16_t sky_ink[8];     /* ... the colors of each palette that are that sky, a bit each */
    int16_t sky_line;        /* and where on the map its horizon is, px */
    uint8_t n_lights;        /* CT_SCENE_FIELD */
    uint8_t dim;             /* and how much darker the place is for them, 255: black */
    const ct_scene_light *light;
    uint8_t n_chests;        /* CT_SCENE_FIELD */
    ct_scene_chest chest[CT_SCENE_MAX_CHESTS];
    int16_t window[4];   /* front: a painted window and the floor its light falls on, both as map px x, y; 0, ..: none */
    uint8_t n_effects;
    struct { uint8_t kind, who; int16_t x, y, x2, y2; } effect[8];   /* who: index in object[], 0xFF: nobody */
    uint8_t rocky;           /* how much its ground and walls are bare rock, 0-255 */
    uint8_t panels;          /* how much the lamps, buttons and screens in its art shine, 0-255 */
    uint8_t metal, rust;     /* how much they are metal, and how far that has rusted, 0-255 */
    uint8_t shore;       /* the ground goes on past its sides and its foot, whatever hangs behind it */
    uint8_t dark_side;   /* what stands at its edge ends in black: past it the place comes out of the dark (1 left, 2 right) */
    int16_t halves[2];      /* what stands cut in half at the place's sides is made whole: so many px (0: no), from this row down */
    uint8_t ends_here;   /* what stands at its top edge is there once: the ground isn't drawn on past it */
    const uint8_t *own_set;  /* in a fight: for each character of a sprite the color set it is
                                otherwise seen in, + 1 (0: not known); NULL: a flash is as it is */
    uint8_t sets_swapped;   /* in a fight, just now: the enemies have the sprite colors light is mixed into (4-7) */
    uint8_t painted_foe;    /* who they fight is the place's own picture, its sprites pieces of it: no line round them */
    uint8_t beams;           /* its third layer is of beams of daylight, from a hole to the ground */
    uint8_t sand;            /* its ground is sand that runs to where it sinks, its third layer a picture of that */
    uint8_t n_relief;        /* CT_SCENE_FIELD */
    const ct_scene_relief *relief;
    uint8_t shaft;           /* it hangs over one: what is CT_SHAPE_BELOW is in the dark, and mist drifts there */
    uint8_t sewer;           /* its water is a dark sheet, half clear, in its second layer: tiles 3B4-3B6, 3FA and 3FB where a pipe spills */
    int16_t cat[2];          /* in it: where the cat sits (map px; 0: nowhere), that looks the part there */
    int16_t prop[2][2];      /* and the box and the can: solid in the view (the same) */
    uint8_t desert;          /* it is a desert, under the open sky: whirls of sand go about there, and nowhere else */
    uint8_t n_wear;          /* CT_SCENE_FIELD */
    const ct_scene_wear *wear;
} ct_scene;
/* ct_scene.effect kinds */
enum {
    CT_EFFECT_BOLTS = 1,   /* strokes of lightning off who; (x, y): their middle */
    CT_EFFECT_BURST,       /* an explosion about (x, y), x2 wide */
    CT_EFFECT_FROST,       /* cold light in the air at (x, y) */
    CT_EFFECT_ICED,        /* who's blade freezes: from its hilt (x, y) to its tip */
    CT_EFFECT_SWEEP,       /* a crescent of ice, bent to the right, in the box (x, y)-(x2, y2) */
    CT_EFFECT_STROKES,     /* who is nothing but strokes of lightning, in that box: its pieces are still its own */
};

/* Module export (optional): describe this frame's scene. Returns 0 with
   out filled, or -1 when the module can't say. */
typedef int (*ct_module_scene_fn)(ct_scene *out);

/* ---- music: what the game asks its sound program to play (audio packs,
   docs/ASSET-PACKS.md) ----
   The module watches the commands the CPU sends through the APU ports
   and says, in its game's own song ids, when a song starts, fades or
   stops. The engine only passes the port writes on and never reads
   game memory for this. */
enum {                       /* ct_music_event.kind */
    CT_MUSIC_PLAY = 1,       /* song starts (or restarts) */
    CT_MUSIC_STOP = 2,       /* no music: the song stops */
    CT_MUSIC_FADE = 3,       /* the music's volume moves to `volume` over `frames` */
};
typedef struct {
    uint8_t kind;            /* CT_MUSIC_* */
    uint8_t song;            /* PLAY: the game's song id */
    uint8_t volume;          /* FADE: the target, 0 (silent) - 255 (the song's full volume) */
    uint8_t resume;          /* PLAY: 1: go on from where the song was interrupted */
    uint16_t frames;         /* FADE: how long, in frames (0: at once) */
} ct_music_event;

typedef struct {
    /* Every CPU write to an APU port (0-3), with what the CPU has last
       written to each port, this write included. Called mid-frame, from
       the CPU's write: it may read memory, never change it. */
    void (*port_write)(unsigned port, uint8_t value, const uint8_t ports[4]);
    /* At the frame edge: the events since the last call, oldest first;
       returns how many it wrote (at most max). */
    int (*events)(ct_music_event *out, int max);
    /* The sound program's APU RAM byte whose bit n is set while DSP voice
       n plays a sound effect, not music; -1 when the module can't tell
       them apart (then a replaced song silences all of the console's
       sound). */
    int32_t sfx_voices_aram;
} ct_music_hooks;

/* ---- text: what the game's text boxes show, as characters (HD text) ----
   For a renderer that draws a box's text with a font of the player's at
   the screen's resolution, over the console's glyphs. The module gives
   the characters it has drawn into each line of a box and where the
   line's 8x8 tiles are in VRAM; the engine finds them on the screen from
   the provenance G-buffer (sched_prov), so wherever the game puts the
   box, the text follows, and a line not on the screen is not drawn. */
#define CT_TEXT_LINES   4
#define CT_TEXT_GLYPHS  64
#define CT_TEXT_COLS    32
#define CT_TEXT_ROWS    2
typedef struct {
    uint32_t ch;             /* Unicode code point (0: a glyph with no character) */
    int16_t x;               /* left edge, px from the line's left */
    uint8_t w;               /* the console font's advance, px */
    uint8_t reserved;
} ct_text_glyph;
typedef struct {
    uint8_t n;               /* glyphs in g[] */
    uint8_t cols, rows;      /* the line's tiles: cols x rows (at most CT_TEXT_COLS x CT_TEXT_ROWS) */
    uint8_t top;             /* glyph cell top, px below the line's top */
    uint8_t height;          /* glyph cell height, px (the console font's) */
    uint8_t reserved[3];
    /* VRAM word address of each 8x8 character of the line, rows x cols:
       the tile drawn at (col, row) from the line's top-left. */
    uint16_t chr[CT_TEXT_ROWS][CT_TEXT_COLS];
    ct_text_glyph g[CT_TEXT_GLYPHS];
} ct_text_line;
typedef struct {
    uint8_t layer;           /* the BG layer (0-3) the lines are drawn on */
    uint8_t n_lines;
    uint8_t fg, shadow;      /* the glyphs' color and shadow: color index within their palette */
    ct_text_line line[CT_TEXT_LINES];
} ct_text;
/* Module export (optional): this frame's text, at the frame edge.
   Returns 0 with out filled (n_lines may be 0), or -1 when the module
   can't say. */
typedef int (*ct_module_text_fn)(ct_text *out);
/* ---- the game's own interface (optional, no ABI change) ----
   Which of the background tiles on the screen are its windows, text,
   gauges..., for a renderer that draws those as elements of its own
   (frontend/hdui.h) in place of the console's pixels. */
enum {                       /* what a screen is */
    CT_UI_SCENE = 0,         /* no interface on it */
    CT_UI_BOXES,             /* windows over the scene (dialogue, a fight) */
    CT_UI_PAGE,              /* all of it (menus) */
};
enum {                       /* ct_ui_tile.kind */
    CT_UI_NONE = 0,          /* the scene's */
    CT_UI_ART,               /* a picture (icons, portraits): shown as it is */
    CT_UI_FRAME, CT_UI_FILL, /* a window's edge (part: which), its inside */
    CT_UI_BACK,              /* the page behind the windows */
    CT_UI_TEXT,              /* one letter of a fixed-width font: ch */
    CT_UI_SMALL,             /* as TEXT, a small label's */
    CT_UI_LINE,              /* part of a line of letters of any width (ct_ui_line) */
    CT_UI_GAUGE,             /* 8 px of a gauge, `part` of them full */
    CT_UI_GAUGE_END,         /* its rounded end: part LEFT or RIGHT */
    CT_UI_HAND,              /* the pointing hand: a sprite, or its quarter `part` (0 TL 1 TR 2 BL 3 BR) */
    CT_UI_ARROW,             /* a sprite: a list goes on this way (part TOP or BOTTOM) */
    CT_UI_BUTTON,            /* the name of a controller button: ch as hdui.h's hdui_button_fn */
};
enum { CT_UI_LEFT = 1, CT_UI_RIGHT = 2, CT_UI_TOP = 4, CT_UI_BOTTOM = 8 };
typedef struct {
    int16_t x, y;            /* its place on the screen, px */
    uint16_t chr;            /* VRAM word address of the character */
    uint8_t layer, pal, bpp, flags;   /* as sched_prov_px (sched.h); layer 4: a sprite */
    /* The module's answer. */
    uint8_t kind, part;
    uint32_t ch;             /* Unicode */
} ct_ui_tile;
typedef int (*ct_module_ui_fn)(ct_ui_tile *t, int n);   /* returns CT_UI_SCENE, _BOXES or _PAGE */
/* Read a line of LINE tiles: 12 rows of w pixels, 1 where the letters'
   color is. Returns how many letters it has, -1: not that font's. */
typedef int (*ct_module_ui_line_fn)(const uint8_t *px, int w, int stride, ct_text_glyph *g, int max);

/* Poses (optional, no ABI change: a module without it has none). A pose
   is one object's whole animation frame as the game assembles it, keyed
   so that the same picture has the same key on any map and in any object
   slot: what asset packs replace as one picture, and what an artist's
   sheet holds (docs/ASSET-PACKS.md, "Poses"). */
typedef struct {
    uint32_t key;            /* the pose: the module's stable id, never 0 */
    uint32_t sheet;          /* which poses go on one sheet (one character) */
    uint16_t w, h;           /* the picture, px: the bounding box of its OAM entries */
    int16_t origin_x, origin_y;   /* the object's foot point in the picture, px */
    uint8_t hflip, vflip;    /* the console draws the picture mirrored */
    char name[22];           /* the sheet's name for files ("pc00", ...): [a-z0-9_] */
} ct_scene_pose;

/* Module export ct_module_pose (optional): the pose of object[obj] of the
   ct_scene the module filled last. With rgba (max pixels) it also draws
   the original picture there, w x h RGBA8, color 0 transparent. Returns
   0, or -1 when the object has no pose this can describe. */
typedef int (*ct_module_pose_fn)(int obj, ct_scene_pose *out, uint8_t *rgba, int max);

typedef struct {
    uint32_t abi;            /* CT_MODULE_ABI the module was built with */
    uint32_t cpu_size;       /* sizeof(CPU) */
    uint32_t func_size;      /* sizeof(ct_func) */
    uint32_t overlay_size;   /* sizeof(ct_overlay_func) */
    ct_tables tables;
    /* The scene export (ABI 4: these two fields and ct_scene's layout). */
    uint32_t scene_size;     /* sizeof(ct_scene) */
    ct_module_scene_fn scene;   /* NULL: no scene description */
    /* The rumble frame hook (ABI 8, rumble.h). */
    ct_module_rumble_fn rumble;   /* NULL: none */
    /* ABI 9: music and text (NULL: none). */
    uint32_t music_size;     /* sizeof(ct_music_hooks) */
    const ct_music_hooks *music;
    uint32_t text_size;      /* sizeof(ct_text) */
    ct_module_text_fn text;
} ct_module_info;

typedef const ct_module_info *(*ct_module_get_fn)(void);

/* Load the module at path and install its tables. Call after bus_init and
   before sched_init. Returns 0, or -1 with the reason in *err. */
int ct_module_load(const char *path, const char **err);

/* The scene source: set by ct_module_load from the module, or at startup
   by a program the game is linked into (func_table_static.c). */
void ct_scene_set_source(ct_module_scene_fn fn);
int ct_scene_available(void);
/* This frame's scene: the module's description plus the console's state.
   Call at the frame edge (the frame hook), while the CPU is stopped.
   Returns 0, or -1 when there is none (no source, or the module has none
   to give); out->mode is then CT_SCENE_OTHER. */
int ct_scene_capture(ct_scene *out);

/* Music and text sources: set like the scene's. ct_music_watch(1) passes
   the CPU's APU port writes to the module (snes_apu_port_hook); 0 stops.
   ct_music_events and ct_text_capture return -1 when there is no source. */
void ct_music_set_source(const ct_music_hooks *hooks);
const ct_music_hooks *ct_music_source(void);
void ct_music_watch(int on);
int ct_music_events(ct_music_event *out, int max);
void ct_text_set_source(ct_module_text_fn fn);
int ct_text_available(void);
int ct_text_capture(ct_text *out);
/* The pose source: ct_module_load finds the module's ct_module_pose, a
   static build sets the game's ct_game_pose (NULL: none). ct_scene_pose
   asks it about object obj of the last ct_scene_capture; -1 without one. */
void ct_pose_set_source(ct_module_pose_fn fn);
/* The interface's source, likewise (ct_module_ui, ct_module_ui_line). */
void ct_ui_set_source(ct_module_ui_fn fn, ct_module_ui_line_fn line);
int ct_ui_available(void);
int ct_ui_tiles(ct_ui_tile *t, int n);
int ct_ui_line(const uint8_t *px, int w, int stride, ct_text_glyph *g, int max);
int ct_pose_available(void);
int ct_scene_pose_of(int obj, ct_scene_pose *out, uint8_t *rgba, int max);

#endif
