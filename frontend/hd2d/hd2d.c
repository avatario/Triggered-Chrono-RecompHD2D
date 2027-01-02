/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HD-2D renderer (hd2d.h). Passes, all full-screen triangles:
 *
 *   1 light     source size   classify pixels from the layer G-buffer,
 *                             relief lighting, actor shadows, contact
 *                             occlusion, rim light, haze  -> lit, mat
 *   2 upscale   picture size  sharp bilinear, split into a foreground
 *                             and a background plane (the behind
 *                             G-buffer fills in under the foreground),
 *                             diorama tilt. Not a pass: upscale.frag is
 *                             compiled into the passes that read the
 *                             picture (3a, 4a, 5), which work it out from
 *                             the source-size targets as they go
 *   3 coc/dof   half size     blur amount, then H and V variable blur,
 *                             both planes at once
 *   4 bloom     1/4 and 1/8   threshold, Gaussian H and V; plus an
 *                             unthresholded 1/8 copy for the side fill,
 *                             made only when the picture leaves sides
 *   5 final     output size   DOF mix, bloom, grade, vignette, grain, UI
 *
 * The 3D diorama (hd2d3d, deck3d) replaces 1 and 2 with its own passes
 * (shadow map, surfaces at the render scale, ambient occlusion, FSR 1's
 * EASU up to the picture size, the UI over it) and runs 3-5 on the result
 * (below, "the 3D diorama").
 *
 * Every intermediate keeps row 0 at the top of the picture (the order the
 * frame is uploaded in); only drawing to the window flips. GL entry points
 * come from SDL_GL_GetProcAddress, so nothing links libGL directly. */
#include "hd2d.h"
#include "acoustics.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "hd2d_shaders.h"   /* generated: tools/embed_text.py */
#include "osd_text.h"   /* port: the message mask, with glyphs */
#include "scene3d.h"
#include "scene3d_life.h"
#include "scene3d_pits.h"
#include "scene3d_ice.h"
#include "scene3d_bolt.h"
#include "scene3d_spell.h"
#include "scene3d_stage.h"
#include "scene3d_stars.h"

#ifndef GL_DST_COLOR
#define GL_DST_COLOR 0x0306
#endif
#define FLAME_ROWS (S3D_FLAME_WORDS / 16)

/* ---- the GL subset used here (values from the Khronos registry) ---- */
typedef unsigned int GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
typedef unsigned char GLboolean, GLubyte;
typedef float GLfloat;
typedef char GLchar;

#define GL_NO_ERROR                 0
#define GL_TRIANGLES                0x0004
#define GL_DEPTH_TEST               0x0B71
#define GL_BLEND                    0x0BE2
#define GL_SCISSOR_TEST             0x0C11
#define GL_UNPACK_ALIGNMENT         0x0CF5
#define GL_PACK_ALIGNMENT           0x0D05
#define GL_TEXTURE_2D               0x0DE1
#define GL_UNSIGNED_BYTE            0x1401
#define GL_FLOAT                    0x1406
#define GL_HALF_FLOAT               0x140B
#define GL_RED                      0x1903
#define GL_RG                       0x8227
#define GL_RG16F                    0x822F
#define GL_RGBA                     0x1908
#define GL_VENDOR                   0x1F00
#define GL_RENDERER                 0x1F01
#define GL_VERSION                  0x1F02
#define GL_NEAREST                  0x2600
#define GL_LINEAR                   0x2601
#define GL_TEXTURE_MAG_FILTER       0x2800
#define GL_TEXTURE_MIN_FILTER       0x2801
#define GL_TEXTURE_WRAP_S           0x2802
#define GL_TEXTURE_WRAP_T           0x2803
#define GL_COLOR_BUFFER_BIT         0x00004000
#define GL_CLAMP_TO_EDGE            0x812F
#define GL_TEXTURE0                 0x84C0
#define GL_RGBA8                    0x8058
#define GL_RGB10_A2                 0x8059
#define GL_UNSIGNED_INT_2_10_10_10_REV 0x8368
#define GL_R8                       0x8229
#define GL_RGBA16F                  0x881A
#define GL_R8UI                     0x8232
#define GL_RGBA8UI                  0x8D7C
#define GL_RED_INTEGER              0x8D94
#define GL_FRAGMENT_SHADER          0x8B30
#define GL_VERTEX_SHADER            0x8B31
#define GL_COMPILE_STATUS           0x8B81
#define GL_LINK_STATUS              0x8B82
#define GL_INFO_LOG_LENGTH          0x8B84
#define GL_FRAMEBUFFER              0x8D40
#define GL_FRAMEBUFFER_COMPLETE     0x8CD5
#define GL_COLOR_ATTACHMENT0        0x8CE0
#define GL_COLOR_ATTACHMENT1        0x8CE1
#define GL_COLOR_ATTACHMENT2        0x8CE2
#define GL_READ_FRAMEBUFFER         0x8CA8
#define GL_DRAW_FRAMEBUFFER         0x8CA9
/* The 3D diorama's (scene3d.h). */
#define GL_NONE                     0
#define GL_FALSE                    0
#define GL_LESS                     0x0201
#define GL_LEQUAL                   0x0203
#define GL_DEPTH_BUFFER_BIT         0x00000100
#define GL_UNSIGNED_SHORT           0x1403
#define GL_UNSIGNED_INT             0x1405
#define GL_DEPTH_COMPONENT          0x1902
#define GL_CONSTANT_ALPHA           0x8003
#define GL_ONE_MINUS_CONSTANT_ALPHA 0x8004
#define GL_POLYGON_OFFSET_FILL      0x8037
#define GL_DEPTH_COMPONENT24        0x81A6
#define GL_R16UI                    0x8234
#define GL_R32UI                    0x8236
#define GL_TEXTURE_COMPARE_MODE     0x884C
#define GL_TEXTURE_COMPARE_FUNC     0x884D
#define GL_COMPARE_REF_TO_TEXTURE   0x884E
#define GL_ARRAY_BUFFER             0x8892
#define GL_ELEMENT_ARRAY_BUFFER     0x8893
#define GL_STREAM_DRAW              0x88E0
#define GL_STATIC_DRAW              0x88E4
#define GL_DEPTH_ATTACHMENT         0x8D00
typedef ptrdiff_t GLsizeiptr;
/* port: asset packs */
#define GL_TEXTURE_2D_ARRAY         0x8C1A
#define GL_RGBA16UI                 0x8D76
#define GL_RGBA_INTEGER             0x8D99
#define GL_LINEAR_MIPMAP_LINEAR     0x2703
#define GL_TEXTURE_MAX_LEVEL        0x813D
#define GL_MAX_TEXTURE_SIZE         0x0D33
/* the 3D world map */
#define GL_REPEAT                   0x2901
#define GL_ZERO                     0
#define GL_ONE                      1
#define GL_SRC_ALPHA                0x0302
#define GL_ONE_MINUS_SRC_ALPHA      0x0303

#define GL_FUNCS(X)                                                                           \
    X(const GLubyte *, glGetString, (GLenum name))                                            \
    X(GLenum, glGetError, (void))                                                             \
    X(void, glViewport, (GLint x, GLint y, GLsizei w, GLsizei h))                             \
    X(void, glClearColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a))                       \
    X(void, glClear, (GLbitfield mask))                                                       \
    X(void, glDisable, (GLenum cap))                                                          \
    X(void, glFinish, (void))                                                                 \
    X(void, glPixelStorei, (GLenum pname, GLint param))                                       \
    X(void, glReadPixels, (GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, void *p)) \
    X(void, glGenTextures, (GLsizei n, GLuint *t))                                            \
    X(void, glDeleteTextures, (GLsizei n, const GLuint *t))                                   \
    X(void, glBindTexture, (GLenum target, GLuint t))                                         \
    X(void, glActiveTexture, (GLenum unit))                                                   \
    X(void, glTexParameteri, (GLenum target, GLenum pname, GLint param))                      \
    X(void, glTexImage2D, (GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h,      \
                           GLint border, GLenum fmt, GLenum type, const void *data))          \
    X(void, glTexSubImage2D, (GLenum target, GLint level, GLint x, GLint y, GLsizei w,        \
                              GLsizei h, GLenum fmt, GLenum type, const void *data))          \
    X(void, glGenFramebuffers, (GLsizei n, GLuint *f))                                        \
    X(void, glDeleteFramebuffers, (GLsizei n, const GLuint *f))                               \
    X(void, glBindFramebuffer, (GLenum target, GLuint f))                                     \
    X(void, glFramebufferTexture2D, (GLenum target, GLenum att, GLenum tt, GLuint t, GLint l)) \
    X(GLenum, glCheckFramebufferStatus, (GLenum target))                                      \
    X(void, glDrawBuffers, (GLsizei n, const GLenum *bufs))                                   \
    X(GLuint, glCreateShader, (GLenum type))                                                  \
    X(void, glShaderSource, (GLuint s, GLsizei n, const GLchar *const *src, const GLint *len)) \
    X(void, glCompileShader, (GLuint s))                                                      \
    X(void, glGetShaderiv, (GLuint s, GLenum pname, GLint *v))                                \
    X(void, glGetShaderInfoLog, (GLuint s, GLsizei max, GLsizei *len, GLchar *log))           \
    X(void, glDeleteShader, (GLuint s))                                                       \
    X(GLuint, glCreateProgram, (void))                                                        \
    X(void, glAttachShader, (GLuint p, GLuint s))                                             \
    X(void, glLinkProgram, (GLuint p))                                                        \
    X(void, glGetProgramiv, (GLuint p, GLenum pname, GLint *v))                               \
    X(void, glGetProgramInfoLog, (GLuint p, GLsizei max, GLsizei *len, GLchar *log))          \
    X(void, glDeleteProgram, (GLuint p))                                                      \
    X(void, glUseProgram, (GLuint p))                                                         \
    X(GLint, glGetUniformLocation, (GLuint p, const GLchar *name))                            \
    X(void, glUniform1i, (GLint loc, GLint v))                                                \
    X(void, glUniform1f, (GLint loc, GLfloat v))                                              \
    X(void, glUniform2f, (GLint loc, GLfloat a, GLfloat b))                                   \
    X(void, glUniform2i, (GLint loc, GLint a, GLint b))                                       \
    X(void, glUniform3i, (GLint loc, GLint a, GLint b, GLint c))                              \
    X(void, glUniform4ui, (GLint loc, GLuint a, GLuint b, GLuint c, GLuint d))                \
    X(void, glUniform4i, (GLint loc, GLint a, GLint b, GLint c, GLint d))                     \
    X(void, glUniform3f, (GLint loc, GLfloat a, GLfloat b, GLfloat c))                        \
    X(void, glUniform4f, (GLint loc, GLfloat a, GLfloat b, GLfloat c, GLfloat d))             \
    X(void, glUniform3fv, (GLint loc, GLsizei n, const GLfloat *v))                           \
    X(void, glUniform4fv, (GLint loc, GLsizei n, const GLfloat *v))                           \
    X(void, glGenVertexArrays, (GLsizei n, GLuint *v))                                        \
    X(void, glDeleteVertexArrays, (GLsizei n, const GLuint *v))                               \
    X(void, glBindVertexArray, (GLuint v))                                                    \
    X(void, glDrawArrays, (GLenum mode, GLint first, GLsizei count))                          \
    X(void, glEnable, (GLenum cap))                                                           \
    X(void, glDepthFunc, (GLenum f))                                                          \
    X(void, glDepthMask, (GLboolean on))                                                      \
    X(void, glBlendFunc, (GLenum s, GLenum d))                                                \
    X(void, glBlendColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a))                       \
    X(void, glPolygonOffset, (GLfloat factor, GLfloat units))                                 \
    X(void, glReadBuffer, (GLenum b))                                                         \
    X(void, glGenBuffers, (GLsizei n, GLuint *b))                                             \
    X(void, glDeleteBuffers, (GLsizei n, const GLuint *b))                                    \
    X(void, glBindBuffer, (GLenum target, GLuint b))                                          \
    X(void, glBufferData, (GLenum target, GLsizeiptr size, const void *data, GLenum usage))   \
    X(void, glEnableVertexAttribArray, (GLuint i))                                            \
    X(void, glVertexAttribPointer, (GLuint i, GLint n, GLenum t, GLboolean norm, GLsizei stride, \
                                    const void *off))                                         \
    X(void, glVertexAttribIPointer, (GLuint i, GLint n, GLenum t, GLsizei stride, const void *off)) \
    X(void, glDrawElements, (GLenum mode, GLsizei n, GLenum t, const void *off))              \
    X(void, glUniformMatrix4fv, (GLint loc, GLsizei n, GLboolean transpose, const GLfloat *m)) \
    X(void, glTexImage3D, (GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h,      \
                           GLsizei d, GLint border, GLenum fmt, GLenum type, const void *data)) \
    X(void, glTexSubImage3D, (GLenum target, GLint level, GLint x, GLint y, GLint z,          \
                              GLsizei w, GLsizei h, GLsizei d, GLenum fmt, GLenum type,       \
                              const void *data))                                              \
    X(void, glGenerateMipmap, (GLenum target))                                                \
    X(void, glGetIntegerv, (GLenum pname, GLint *v))                                          \
    X(void, glBlendFuncSeparate, (GLenum sc, GLenum dc, GLenum sa, GLenum da))

#define X(ret, name, args) typedef ret (*PFN_##name) args; static PFN_##name p_##name;
GL_FUNCS(X)
#undef X

static int load_gl(void)
{
    int missing = 0;
#define X(ret, name, args)                                                     \
    {                                                                          \
        void *sym = SDL_GL_GetProcAddress(#name);                              \
        memcpy(&p_##name, &sym, sizeof sym); /* object -> function pointer */  \
    }                                                                          \
    if (!p_##name) {                                                           \
        fprintf(stderr, "hd2d: missing GL function %s\n", #name);             \
        missing = 1;                                                           \
    }
    GL_FUNCS(X)
#undef X
    return missing ? -1 : 0;
}

/* ---- optional per-pass GPU timing ----
   CT_HD2D_PROFILE=FILE writes one line per frame: GPU time per pass from
   timestamp queries (GL 3.3 / ARB_timer_query, or ES with
   EXT_disjoint_timer_query), read back a few frames later so nothing
   stalls, plus the CPU time of the scene analysis and of the uploads. */
#define GL_TIMESTAMP                0x8E28
#define GL_QUERY_RESULT             0x8866
#define GL_EXTENSIONS               0x1F03
typedef unsigned long long GLuint64;
typedef void (*PFN_glGenQueries)(GLsizei n, GLuint *ids);
typedef void (*PFN_glDeleteQueries)(GLsizei n, const GLuint *ids);
typedef void (*PFN_glQueryCounter)(GLuint id, GLenum target);
typedef void (*PFN_glGetQueryObjectui64v)(GLuint id, GLenum pname, GLuint64 *v);

enum { PROF_MARKS = 24, PROF_RING = 4 };

static struct {
    FILE *f;
    PFN_glGenQueries gen;
    PFN_glDeleteQueries del;
    PFN_glQueryCounter counter;
    PFN_glGetQueryObjectui64v get;
    GLuint q[PROF_RING][PROF_MARKS];
    const char *name[PROF_RING][PROF_MARKS];
    int n[PROF_RING];
    unsigned frame[PROF_RING];
    double analyze_ms[PROF_RING], upload_ms[PROF_RING], submit_ms[PROF_RING],
        total_ms[PROF_RING];
    int slot;
} prof;

static void *gl_sym(const char *name)
{
    return SDL_GL_GetProcAddress(name);
}

static void prof_init(int gles)
{
    if (prof.f) {   /* a second init, after the first context failed */
        fclose(prof.f);
        memset(&prof, 0, sizeof prof);
    }
    const char *path = getenv("CT_HD2D_PROFILE");
    if (!path || !*path)
        return;
    void *gen = gl_sym("glGenQueries"), *del = gl_sym("glDeleteQueries");
    void *counter = gl_sym(gles ? "glQueryCounterEXT" : "glQueryCounter");
    void *get = gl_sym(gles ? "glGetQueryObjectui64vEXT" : "glGetQueryObjectui64v");
    /* (glGetString(GL_EXTENSIONS) is an error in a core profile.) */
    const char *ext = gles ? (const char *)p_glGetString(GL_EXTENSIONS) : NULL;
    if (gles && !(ext && strstr(ext, "GL_EXT_disjoint_timer_query")))
        counter = NULL;
    if (!gen || !del || !counter || !get) {
        fprintf(stderr, "hd2d: CT_HD2D_PROFILE: no timer queries here\n");
        return;
    }
    memcpy(&prof.gen, &gen, sizeof gen);
    memcpy(&prof.del, &del, sizeof del);
    memcpy(&prof.counter, &counter, sizeof counter);
    memcpy(&prof.get, &get, sizeof get);
    if (!(prof.f = fopen(path, "w"))) {
        fprintf(stderr, "hd2d: cannot write %s\n", path);
        return;
    }
    prof.gen(PROF_RING * PROF_MARKS, &prof.q[0][0]);
}

/* A timestamp at the end of the pass called name (the first one, "start",
   only opens the frame). */
static void prof_mark(const char *name)
{
    int s = prof.slot;
    if (prof.f && prof.n[s] < PROF_MARKS) {
        prof.counter(prof.q[s][prof.n[s]], GL_TIMESTAMP);
        prof.name[s][prof.n[s]++] = name;
    }
}

static int prof_fight;   /* (now, a few frames after the one written) */
/* Write out the frame recorded in the ring slot about to be reused. */
static void prof_flush(int s)
{
    if (!prof.f || prof.n[s] < 2)
        return;
    GLuint64 t[PROF_MARKS];
    for (int k = 0; k < prof.n[s]; k++)
        prof.get(prof.q[s][k], GL_QUERY_RESULT, &t[k]);
    fprintf(prof.f, "frame=%u total=%.4f analyze=%.4f upload=%.4f submit=%.4f gpu=%.4f",
            prof.frame[s], prof.total_ms[s], prof.analyze_ms[s], prof.upload_ms[s],
            prof.submit_ms[s], (double)(t[prof.n[s] - 1] - t[0]) / 1e6);
    for (int k = 1; k < prof.n[s]; k++)
        fprintf(prof.f, " %s=%.4f", prof.name[s][k], (double)(t[k] - t[k - 1]) / 1e6);
    fprintf(prof.f, " fight=%d\n", prof_fight);
    fflush(prof.f);
    prof.n[s] = 0;
}

static double ms_since(uint64_t t0)
{
    return (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 /
           (double)SDL_GetPerformanceFrequency();
}

/* ---- settings ---- */

typedef struct {
    float relief, shadow, ao, rim, haze, point_light;
    float dof_tilt, dof_depth, dof_radius;
    float bloom, bloom_threshold;
    float exposure, saturation, contrast, vignette, grain, split;
    float side_dim;
    float tilt;   /* diorama tilt: foreground enlargement about the focus */
    int effects;
    int bloom_quarter_only;   /* one bloom level, no 1/8 one */
    int side_fill_wide_only;  /* side fill only where the bars are over 20% of the width */
    int scene3d;              /* map views as the 3D diorama, where there is a scene */
    /* The 3D diorama's quality (hd2d.h: hd2d_set_render_scale and the rest):
       the preset's render scale and ambient occlusion strength, and the
       occlusion's size (the render size / ao_div). */
    float render_scale, ao3d;
    int ao_div;
} settings;

static const settings presets[HD2D_PRESETS] = {
    [HD2D_OFF] = {.exposure = 1.0f, .saturation = 1.0f, .contrast = 1.0f, .side_dim = 0.45f},
    [HD2D_SUBTLE] = {.relief = 0.3f, .shadow = 0.5f, .ao = 0.4f, .rim = 0.3f, .haze = 0.25f, .point_light = 0.6f,
                     .dof_tilt = 0.45f, .dof_depth = 0.25f,
                     .dof_radius = 4.0f, .bloom = 0.25f, .bloom_threshold = 0.78f,
                     .exposure = 1.03f, .saturation = 1.06f, .contrast = 1.02f, .vignette = 0.2f,
                     .grain = 0.01f, .split = 0.2f, .side_dim = 0.42f, .tilt = 0.0f, .effects = 1},
    [HD2D_FULL] = {.relief = 0.55f, .shadow = 0.85f, .ao = 0.7f, .rim = 0.6f, .haze = 0.5f, .point_light = 1.2f,
                   .dof_tilt = 0.9f, .dof_depth = 0.5f,
                   .dof_radius = 6.0f, .bloom = 0.45f, .bloom_threshold = 0.7f,
                   .exposure = 1.06f, .saturation = 1.12f, .contrast = 1.04f, .vignette = 0.35f,
                   .grain = 0.018f, .split = 0.35f, .side_dim = 0.42f, .tilt = 0.022f,
                   .effects = 1},
    /* The Steam Deck: HD2D_FULL with a shorter blur, one bloom level (the
       1/4 one, read for both of the final pass's bloom taps) and, at
       16:10, black bars without the side fill. */
    [HD2D_DECK] = {.relief = 0.55f, .shadow = 0.85f, .ao = 0.7f, .rim = 0.6f, .haze = 0.5f, .point_light = 1.2f,
                   .dof_tilt = 0.9f, .dof_depth = 0.5f,
                   .dof_radius = 3.5f, .bloom = 0.4f, .bloom_threshold = 0.7f,
                   .exposure = 1.06f, .saturation = 1.12f, .contrast = 1.04f, .vignette = 0.35f,
                   .grain = 0.018f, .split = 0.35f, .side_dim = 0.42f, .tilt = 0.022f,
                   .effects = 1, .bloom_quarter_only = 1, .side_fill_wide_only = 1},
    /* HD2D_FULL, with the 3D diorama in map views (the rest as HD2D_FULL). */
    [HD2D_3D] = {.relief = 0.55f, .shadow = 0.85f, .ao = 0.7f, .rim = 0.6f, .haze = 0.5f, .point_light = 1.2f,
                 .dof_tilt = 0.9f, .dof_depth = 0.5f,
                 .dof_radius = 6.0f, .bloom = 0.45f, .bloom_threshold = 0.7f,
                 .exposure = 1.06f, .saturation = 1.12f, .contrast = 1.04f, .vignette = 0.35f,
                 .grain = 0.018f, .split = 0.35f, .side_dim = 0.42f, .tilt = 0.022f,
                 .effects = 1, .scene3d = 1, .render_scale = 1.0f, .ao3d = 0.75f, .ao_div = 2},
    /* HD2D_DECK with the 3D diorama: the surfaces at 67% of the picture's
       size and FSR 1 up to it, the ambient occlusion at a quarter. */
    [HD2D_DECK3D] = {.relief = 0.55f, .shadow = 0.85f, .ao = 0.7f, .rim = 0.6f, .haze = 0.5f, .point_light = 1.2f,
                     .dof_tilt = 0.9f, .dof_depth = 0.5f,
                     .dof_radius = 3.5f, .bloom = 0.4f, .bloom_threshold = 0.7f,
                     .exposure = 1.06f, .saturation = 1.12f, .contrast = 1.04f, .vignette = 0.35f,
                     .grain = 0.018f, .split = 0.35f, .side_dim = 0.42f, .tilt = 0.022f,
                     .effects = 1, .bloom_quarter_only = 1, .side_fill_wide_only = 1,
                     .scene3d = 1, .render_scale = 0.67f, .ao3d = 0.75f, .ao_div = 4},
};

static const char *const preset_names[HD2D_PRESETS] = {"off",  "subtle", "hd2d",
                                                        "deck", "hd2d3d", "deck3d"};

static int cur_preset = HD2D_FULL, debug_view, aspect_mode, timing;
/* Eased across frames by hd2d_render (scene brightness, ground share). */
static float one_color;   /* how far a fight's place is all in one pure color, 0-1 */
static float low_light;   /* how dark a place is as a whole, 0-1: its middle tone lies lower */
static float dark_amt = 0.5f, field_amt = 1.0f;

static double last_ms;

void hd2d_set_preset(int p) { cur_preset = p < 0 || p >= HD2D_PRESETS ? HD2D_FULL : p; }
int hd2d_preset(void) { return cur_preset; }
const char *hd2d_preset_name(int p) { return p >= 0 && p < HD2D_PRESETS ? preset_names[p] : "?"; }
void hd2d_set_debug(int v) { debug_view = v < 0 || v >= HD2D_DEBUGS ? 0 : v; }
int hd2d_debug(void) { return debug_view; }
void hd2d_set_aspect(int a) { aspect_mode = a < 0 || a >= HD2D_ASPECTS ? 0 : a; }
int hd2d_aspect(void) { return aspect_mode; }
void hd2d_set_timing(int on) { timing = on; }
int hd2d_wants_scene(void) { return presets[cur_preset].scene3d; }
double hd2d_last_ms(void) { return last_ms; }

/* The 3D diorama's quality, as set (0 / -1: the preset's). */
static float user_render_scale, user_sharpen = -1.0f, user_ao = -1.0f;
static int user_ao_div;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static void white_out(float out[2]);
void hd2d_set_render_scale(float v) { user_render_scale = v > 0.0f ? clampf(v, 0.5f, 1.0f) : 0.0f; }
float hd2d_render_scale(void) { return user_render_scale; }
void hd2d_set_sharpen(float v) { user_sharpen = v < 0.0f ? -1.0f : clampf(v, 0.0f, 1.0f); }
float hd2d_sharpen(void) { return user_sharpen; }
static float user_blur = 0.3f;
static uint8_t pal_shown[256 * 4];   /* the palette as the 3D scene has it */
static int sheet_on;   /* what a fight's third layer shows is light in a shape (hd2d_set_sheet) */
void hd2d_set_sheet(int on) { sheet_on = on; }
static const uint8_t *boxes;
void hd2d_set_boxes(const uint8_t *mask) { boxes = mask; }
static const uint8_t *side_px;   /* past the picture's sides (sched_sides) */
static GLuint t_sides;
void hd2d_set_sides(const uint8_t *px) { side_px = px; }
static int fills, flat_pic;   /* flat_pic: a thing on black (a title): nothing beside it */
void hd2d_set_fills(int on) { fills = on; }
static const int16_t (*wipe)[2];
void hd2d_set_wipe(const int16_t (*rows)[2]) { wipe = rows; }
static int ice_who = -1;
void hd2d_set_ice(int who) { ice_who = who; }
static const uint32_t *whole_px;
static float gone_by[2];      /* how far the clouds under what flies have run by */
static int craft_on;          /* the map's picture is a craft (s3d_craft) */
static int lens_off;          /* a place painted as seen from the front: no near and far in it */
static int whole_part;
void hd2d_set_picture(const uint32_t *px, int part) { whole_px = px, whole_part = part; }
static int spell_pic;   /* ... of fire or ice that scene3d_spell.c makes */
static int bolt_pic;    /* whole_px is of lightning: scene3d_bolt.c draws it */
static int ui_mode;
void hd2d_set_ui(int mode) { ui_mode = mode; }
void hd2d_set_names(int ours) { s3d_no_names = ours; }
static int user_weather = 1, user_life = 1, user_hours = 1;
void hd2d_set_hours(int on) { user_hours = on != 0; }
void hd2d_set_weather(int on) { user_weather = on != 0; }
void hd2d_set_wildlife(int on) { user_life = on != 0; }
void hd2d_set_blur(float v) { user_blur = clampf(v, 0.0f, 1.0f); }
void hd2d_set_ao(float v) { user_ao = v < 0.0f ? -1.0f : clampf(v, 0.0f, 1.0f); }
float hd2d_ao(void) { return user_ao; }
void hd2d_set_ao_size(int div) { user_ao_div = div == 2 || div == 4 ? div : 0; }
int hd2d_ao_size(void) { return user_ao_div; }

/* ---- GL objects ---- */

static float figure_light = 1;   /* figures are lit by their shape; 0: as any sprite */
static int flat_turned;          /* the flat picture is a turned one (mode 7) */
enum { P_EMIT, P_LIGHT, P_COC, P_DOFBLUR, P_BRIGHT, P_GAUSS, P_FINAL, P_COUNT,
       /* the 3D diorama's: its surfaces, their shadow map, the UI over them,
          and the picture's passes again with scene3d_pic.frag for upscale.frag */
       P3_SCENE = P_COUNT, P3_SHADOW, P3_UI, P3_COC, P3_BRIGHT, P3_FINAL,
       /* its ambient occlusion and blur, and FSR 1's EASU */
       P3_AOPREP, P3_AO, P3_AOBLUR, P3_EASU,
       /* the light in the air, and its adding on */
       P3_RAYS, P3_DROPS, P3_WEATHER, P3_FLASH, P3_SKY, P3_ADD, P3_BACK, P3_BELOW,
       /* the lens (depth of field) */
       P3_LENSPREP, P3_LENS,
       /* the world map's surfaces and shadow map (WORLD_MAP) */
       P3_WSCENE, P3_WSHADOW,
       /* port: asset packs' models (MODEL) */
       P3_MSCENE, P3_MSHADOW, P_ALL };

typedef struct {
    GLuint tex, fbo;
    int w, h;
} target;

static struct {
    int gles, ready;
    GLenum float_fmt, float_type;   /* RGBA16F if renderable, else RGBA8 */
    GLuint prog[P_ALL];
    GLuint vao;
    GLuint t_color, t_layer;        /* uploads, source size */
    GLuint t_behind, t_blayer;      /* the behind G-buffer, source size */
    GLuint t_lit, t_mat, t_back, fbo_light; /* pass 1 targets, source size */
    target half[2], fgh[2];         /* pass 3: background, foreground plane */
    GLuint fbo_dof[2];              /* half[k] and fgh[k] */
    target quarter[2], eighth[2], soft[2], out;
    GLuint fbo_quarter;             /* quarter[0] (bloom) and [1] (plain) */
    target emit[2];                 /* point-light map, source / 4 */
    int pic_w, pic_h, out_w, out_h;
    float focus_y;
    unsigned frame;
    GLuint t_text;                  /* port: HD text overlay (hd2d_set_text_overlay) */
    target held;                    /* the last scene, small, for behind a page (hd2d_set_ui) */
    int have_held;
    float page_amt;
    unsigned text_gen;              /* what t_text holds */
    int text_w, text_h;
    /* On-screen message: text, frames left, and its mask texture. */
    char osd_text[160];   /* port: room for [token] glyphs */
    int osd_frames, osd_dirty, osd_w, osd_h;
    GLuint t_osd;
    /* The 3D diorama (scene3d.h): ok once its programs built. */
    struct {
        int ok;
        const ct_scene *scene;      /* hd2d_set_scene's, for this render */
        float amt;                  /* 0: the 2D path, 1: 3D; eased between (crossfade) */
        GLuint t_vram, t_cgram;     /* the console's VRAM (R16UI 256x128) and CGRAM */
        GLuint drops_vao, drops_vbo;     /* water in the air */
        GLuint t_life;                   /* small creatures (scene3d_life.h) */
        float weather, life, storm;
        GLuint vao[2], vbo[2], ebo[2];   /* 0: the map, 1: this frame's sprites */
        int map_ni, map_ni_floor, spr_ni;
        uint32_t map_gen;           /* scene generation the map mesh is from */
        int map_mode;               /* and its mode (field, world) */
        uint32_t empty_hash;        /* and which BG tiles were empty then */
        int have_map;
        s3d_mesh map, spr;
        GLuint t_color, t_mat, t_depth, fbo, fbo_lit;   /* render size (the picture's x render scale) */
        int w, h;
        /* Below a render scale of 1: the picture-size target EASU fills
           and the UI goes over (RGB10_A2: fsr_easu.frag's encoding). */
        GLuint t_up, fbo_up;
        int up_w, up_h;
        target ao[3];                 /* ambient occlusion, the blur's scratch, its input */
        int pic_w, pic_h, scaled;     /* the last 3D frame: its picture size, upscaled */
        float ao_amt;                 /* and its occlusion strength */
        GLuint t_shadow, fbo_shadow;
        GLuint t_edges;      /* the sprites' outer edges (s3d_edges), unit 5 */
        float lens;          /* how wide open the lens is, 1: as it is */
        float dtilt, dyaw;   /* port: hd2d_set_camera_offset (gyro), degrees */
        float ao_radius;                  /* ambient occlusion's reach, map px */
        float tilt, fov, zoom, stretch;   /* camera: degrees from straight down, vertical fov,
                                             zoom; sprites' height scale */
        int hmax;
        float look[2];   /* not 0: look here, not at the player */
        int camlog;
        float fit;       /* how far it may come nearer to fill the picture with a small place (1: as it likes) */
        /* The world map (CT_SCENE_WORLD, scene3d_world.c): the ground's
           normals, the overlay's tilemap; its own camera; entrance marks. */
        GLuint t_cover, t_forms;         /* the world map's clouds, seen from above; its flyers' outlines */
        GLuint t_world_nrm, t_overlay, t_back, t_flow, t_shore, t_plain;
        /* Console pixels the scene doesn't hold (s3d_box_mask): R8UI, the
           console's size; laid flat over the 3D picture with the UI. */
        GLuint t_box;
        float wtilt, wzoom;
        int marks;
        /* The light: clouds' shadows, sun rays, bounced light, water, lava (0: off). */
        float clouds, rays, bounce, water, lava, lamps, fx, rooms, seams;
        target air;   /* rays.frag's, half the render size */
    } s3;
    /* port: asset packs: the atlas (array texture), its entries (two
       RGBA16UI texels each, 1024 entries a row), the per-pixel map. */
    GLuint t_pack_atlas, t_pack_rects, t_pack_map;
    int pack_entries;
    const uint16_t *pack_map;
    int pack_on, pack_have_behind;   /* this frame */
    /* 3D: (VRAM address / 8, palette + 8 for sprites) -> entry + 1 */
    hd2d_tile_lookup pack_lookup;
    void *pack_lookup_user;
    GLuint t_pack_lut;
    int pack3d_on;                   /* this frame */
    /* port: asset packs' models (hd2d_pack_models): the source, and what
       it gave for the current map (one buffer, its parts, textures). */
    hd2d_model_fn model_fn;
    void *model_user;
    unsigned model_gen, model_built;  /* hd2d_pack_models calls; the map's models are from */
    GLuint m_vao, m_vbo, m_ebo;
    GLuint *m_tex;
    int m_ntex, m_ni;
    hd2d_mpart *m_part;
    int m_nparts;
    /* Uniform locations, looked up once (key: program, name literal). */
    struct { const char *name; int prog; GLint loc; } uloc[2048];
} g;

/* port: a pack's transparent texels show the behind G-buffer's pixel. */
int hd2d_wants_behind(void) { return presets[cur_preset].effects || g.pack_entries > 0; }

static GLuint make_tex(int w, int h, GLint ifmt, GLenum fmt, GLenum type, GLint filter);

/* Rows of the VRAM texture one object's parts take. */
enum { PART_ROWS = CT_SCENE_PART_WORDS / 256 };

/* port: asset packs (hd2d.h). The 3D lookup: (VRAM address / 8, palette
   + 8 for sprites) -> atlas entry + 1. */
enum { PACK_LUT_W = 4096, PACK_LUT_H = 16 };

/* port: asset packs (hd2d.h). */
static void pack_textures_init(void)
{
    static const uint16_t zero[4] = {0, 0, 0, 0};
    static const uint8_t clear[4] = {0, 0, 0, 0};
    g.t_pack_map = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA16UI, GL_RGBA_INTEGER,
                            GL_UNSIGNED_SHORT, GL_NEAREST);
    g.t_pack_rects = make_tex(1, 1, GL_RGBA16UI, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, GL_NEAREST);
    g.t_pack_lut = make_tex(PACK_LUT_W, PACK_LUT_H, GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT,
                            GL_NEAREST);
    /* (the entries' texture, not the lookup made last: OpenGL ES refuses
       an RGBA_INTEGER upload to an R16UI texture) */
    p_glBindTexture(GL_TEXTURE_2D, g.t_pack_rects);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, zero);
    p_glGenTextures(1, &g.t_pack_atlas);
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, g.t_pack_atlas);
    p_glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 1, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, clear);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
}

void hd2d_pack_atlas(const uint8_t *rgba, int size, int pages, const int *rects, int n)
{
    if (!g.ready)
        return;
    g.pack_entries = 0;
    if (!rgba || n <= 0 || size <= 0 || pages <= 0)
        return;
    GLint max = 0;
    p_glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max);
    if (size > max) {
        fprintf(stderr, "hd2d: pack atlas %d over the GPU's %d texels: not used\n", size, max);
        return;
    }
    /* Entries: texel 2k (page, x, y, w), 2k + 1 (h, src_w, src_h, its surface's page or 0). */
    int rows = (n + 1023) / 1024, cols = n < 1024 ? n * 2 : 2048;
    uint16_t *t = calloc((size_t)rows * cols * 4, sizeof *t);
    if (!t)
        return;
    for (int k = 0; k < n; k++) {
        uint16_t *e = t + ((size_t)(k / 1024) * cols + (k % 1024) * 2) * 4;
        for (int c = 0; c < 8; c++)
            e[c] = (uint16_t)rects[k * 8 + c];
    }
    p_glBindTexture(GL_TEXTURE_2D, g.t_pack_rects);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16UI, cols, rows, 0, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, t);
    free(t);
    int levels = 1;
    while ((size >> levels) >= 64 && levels < 4)
        levels++;
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, g.t_pack_atlas);
    p_glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, size, size, pages, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                   rgba);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, levels - 1);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    p_glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    GLenum err = p_glGetError();
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "hd2d: pack atlas upload failed (GL error 0x%x)\n", err);
        return;
    }
    g.pack_entries = n;
}

void hd2d_pack_map(const uint16_t *map) { g.pack_map = map; }

void hd2d_pack_tiles(hd2d_tile_lookup fn, void *user)
{
    g.pack_lookup = fn;
    g.pack_lookup_user = user;
}

void hd2d_pack_models(hd2d_model_fn fn, void *user)
{
    g.model_fn = fn;
    g.model_user = user;
    g.model_gen++;   /* the map is rebuilt with them at the next 3D frame */
}

static GLint U(int prog, const char *name);
static void bind_tex(int unit, GLuint tex);

/* port: the models' GL objects for this map (none if out has none). */
static void models_free(void)
{
    if (g.m_ntex)
        p_glDeleteTextures(g.m_ntex, g.m_tex);
    free(g.m_tex);
    free(g.m_part);
    g.m_tex = NULL;
    g.m_part = NULL;
    g.m_ntex = g.m_nparts = g.m_ni = 0;
}

static void models_upload(const hd2d_models *m)
{
    models_free();
    if (!m || !m->ni || !m->nv || !m->nparts)
        return;
    g.m_part = malloc(sizeof *g.m_part * (size_t)m->nparts);
    g.m_tex = m->ntex ? calloc((size_t)m->ntex, sizeof *g.m_tex) : NULL;
    if (!g.m_part || (m->ntex && !g.m_tex)) {
        models_free();
        return;
    }
    memcpy(g.m_part, m->part, sizeof *g.m_part * (size_t)m->nparts);
    g.m_nparts = m->nparts;
    if (!g.m_vao) {
        p_glGenVertexArrays(1, &g.m_vao);
        p_glGenBuffers(1, &g.m_vbo);
        p_glGenBuffers(1, &g.m_ebo);
        p_glBindVertexArray(g.m_vao);
        p_glBindBuffer(GL_ARRAY_BUFFER, g.m_vbo);
        p_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.m_ebo);
        p_glEnableVertexAttribArray(0);
        p_glEnableVertexAttribArray(1);
        p_glEnableVertexAttribArray(3);
        p_glEnableVertexAttribArray(4);
        p_glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(hd2d_mvertex),
                                (const void *)offsetof(hd2d_mvertex, x));
        p_glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(hd2d_mvertex),
                                (const void *)offsetof(hd2d_mvertex, u));
        p_glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(hd2d_mvertex),
                                (const void *)offsetof(hd2d_mvertex, nx));
        p_glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, 1, sizeof(hd2d_mvertex),
                                (const void *)offsetof(hd2d_mvertex, rgba));
    }
    p_glBindVertexArray(g.m_vao);
    p_glBindBuffer(GL_ARRAY_BUFFER, g.m_vbo);
    p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(hd2d_mvertex) * (size_t)m->nv), m->v,
                   GL_STATIC_DRAW);
    p_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.m_ebo);
    p_glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(sizeof(uint32_t) * (size_t)m->ni), m->idx,
                   GL_STATIC_DRAW);
    p_glBindVertexArray(g.vao);
    g.m_ni = m->ni;
    if (m->ntex) {
        p_glGenTextures(m->ntex, g.m_tex);
        g.m_ntex = m->ntex;
    }
    for (int k = 0; k < m->ntex; k++) {
        const hd2d_mtex *t = &m->tex[k];
        p_glBindTexture(GL_TEXTURE_2D, g.m_tex[k]);
        p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, t->w, t->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, t->rgba);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        if (t->linear) {
            p_glGenerateMipmap(GL_TEXTURE_2D);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        } else {
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        }
    }
    p_glBindTexture(GL_TEXTURE_2D, 0);
}

/* port: draw the models (prog P3_MSCENE or P3_MSHADOW), at each of the
   map's copies (offsets: copies, n). */
static void models_draw(int prog, const float (*offs)[2], int n)
{
    if (!g.m_ni)
        return;
    p_glUseProgram(g.prog[prog]);
    p_glUniform1i(U(prog, "uModelTex"), 13);
    p_glBindVertexArray(g.m_vao);
    for (int c = 0; c < n; c++) {
        p_glUniform3f(U(prog, "uOffset"), offs[c][0], 0.0f, offs[c][1]);
        for (int k = 0; k < g.m_nparts; k++) {
            const hd2d_mpart *pt = &g.m_part[k];
            int tex = pt->tex >= 0 && pt->tex < g.m_ntex;
            if (tex)
                bind_tex(13, g.m_tex[pt->tex]);
            p_glUniform2i(U(prog, "uModelMode"), tex, pt->cutout);
            p_glUniform4f(U(prog, "uModelColor"), pt->color[0], pt->color[1], pt->color[2],
                          pt->color[3]);
            p_glDrawElements(GL_TRIANGLES, pt->count, GL_UNSIGNED_INT,
                             (const void *)(sizeof(uint32_t) * (size_t)pt->first));
        }
    }
    p_glBindVertexArray(g.vao);
}

/* The 3D meshes' BG tiles -> atlas entries, for scene3d.frag's tileTexel.
   Every cell a drawn tile reads is filled this frame, so stale cells are
   never read. */
static uint16_t pack_lut[PACK_LUT_W * PACK_LUT_H];
static uint32_t pack_lut_gen[PACK_LUT_W * PACK_LUT_H], pack_gen;

static void pack_lut_tile(uint32_t t, const ct_scene *sc)
{
    int pal = (int)(t >> S3D_PAL_SHIFT & 7), obj = (t & S3D_OBJ) != 0;
    size_t i = (size_t)(pal + obj * 8) * PACK_LUT_W + ((t & S3D_ADDR_MASK) >> 3);
    if (pack_lut_gen[i] == pack_gen)
        return;
    pack_lut_gen[i] = pack_gen;
    int bpp = t & S3D_2BPP ? 2 : 4;
    pack_lut[i] = obj ? 0 : (uint16_t)g.pack_lookup(g.pack_lookup_user, t & S3D_ADDR_MASK,
                                                   pal * (bpp == 2 ? 4 : 16), bpp, sc->vram,
                                                   sc->cgram);
}

static void pack_lut_add(const s3d_mesh *m, const ct_scene *sc)
{
    for (int k = 0; k < m->nv; k += 4)
        pack_lut_tile(m->v[k].tile, sc);
    /* The world map's overlay (clouds), which the shader looks up itself. */
    const ct_scene_layer *L = &sc->layer[2];
    if (sc->mode == CT_SCENE_WORLD && L->present && L->tiles)
        for (int y = 0; y < sc->overlay_h && y < 128; y++)
            for (int x = 0; x < sc->overlay_w && x < CT_SCENE_WORLD_STRIDE; x++) {
                uint16_t e = L->tiles[y * CT_SCENE_WORLD_STRIDE + x];
                pack_lut_tile(((L->chr_base + (e & 0x3FFu) * (L->bpp == 2 ? 8u : 16u)) &
                               S3D_ADDR_MASK) | (uint32_t)((e >> 10) & 7) << S3D_PAL_SHIFT |
                                  (L->bpp == 2 ? S3D_2BPP : 0),
                              sc);
            }
}

static GLuint make_tex(int w, int h, GLint ifmt, GLenum fmt, GLenum type, GLint filter);
static int s3d_init(void);
static void s3d_shutdown(void);

void hd2d_set_scene(const ct_scene *scene) { g.s3.scene = scene; }

/* port: the user's 3D camera (hd2d_set_camera), kept apart from g, which
   hd2d_init clears; s3d_params_init starts from it. */
static float user_tilt = 40.0f, user_zoom = 0.75f;

void hd2d_set_camera(float tilt, float zoom)
{
    user_tilt = tilt < 0 ? 0 : tilt > 80 ? 80 : tilt;
    user_zoom = zoom < 0.25f ? 0.25f : zoom > 4 ? 4 : zoom;
    g.s3.tilt = user_tilt;
    g.s3.zoom = user_zoom;
}

void hd2d_camera(float *tilt, float *zoom)
{
    *tilt = user_tilt;
    *zoom = user_zoom;
}

/* port: the world map's camera (hd2d_set_world_camera), as above. */
static float user_wtilt = 40.0f, user_wzoom = 0.75f;

void hd2d_set_world_camera(float tilt, float zoom)
{
    user_wtilt = tilt < 0 ? 0 : tilt > 80 ? 80 : tilt;
    user_wzoom = zoom < 0.25f ? 0.25f : zoom > 4 ? 4 : zoom;
    g.s3.wtilt = user_wtilt;
    g.s3.wzoom = user_wzoom;
}

void hd2d_world_camera(float *tilt, float *zoom)
{
    *tilt = user_wtilt;
    *zoom = user_wzoom;
}

void hd2d_set_camera_offset(float dtilt, float dyaw)
{
    float m = HD2D_CAMERA_MAX;
    g.s3.dtilt = dtilt < -m ? -m : dtilt > m ? m : dtilt;
    g.s3.dyaw = dyaw < -m ? -m : dyaw > m ? m : dyaw;
}

#define OSD_FRAMES 130   /* about two seconds, the last 20 fading */

void hd2d_osd(const char *text)
{
    snprintf(g.osd_text, sizeof g.osd_text, "%s", text);
    g.osd_frames = OSD_FRAMES;
    g.osd_dirty = 1;
}

/* port: HD text (hd2d.h): the frontend's overlay, kept here (hd2d_init
   clears g) and uploaded to g.t_text when its generation changes. */
static struct {
    const uint8_t *rgba;
    int w, h;
    float x, y, cw, ch;
    unsigned gen;
} text_ov;

void hd2d_set_text_overlay(const uint8_t *rgba, int w, int h, float x, float y, float cw,
                           float ch, unsigned gen)
{
    text_ov.rgba = w > 0 && h > 0 ? rgba : NULL;
    text_ov.w = w;
    text_ov.h = h;
    text_ov.x = x;
    text_ov.y = y;
    text_ov.cw = cw;
    text_ov.ch = ch;
    text_ov.gen = gen;
}

static void text_upload(void)
{
    if (!text_ov.rgba || (g.t_text && g.text_gen == text_ov.gen))
        return;
    if (!g.t_text || g.text_w != text_ov.w || g.text_h != text_ov.h) {
        if (g.t_text)
            p_glDeleteTextures(1, &g.t_text);
        g.t_text = make_tex(text_ov.w, text_ov.h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        g.text_w = text_ov.w;
        g.text_h = text_ov.h;
    }
    p_glBindTexture(GL_TEXTURE_2D, g.t_text);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, text_ov.w, text_ov.h, GL_RGBA, GL_UNSIGNED_BYTE,
                      text_ov.rgba);
    g.text_gen = text_ov.gen;
}

/* Rasterize the message into its mask texture (1 = text), with button
   glyphs (port: osd_text.h; OSD_OS texels per font pixel). */
static void osd_upload(void)
{
    uint8_t *mask;
    int w, h;
    g.osd_dirty = 0;
    if (osd_text_mask(g.osd_text, &mask, &w, &h))
        return;
    g.osd_w = w / OSD_OS;   /* units: the rectangle on screen */
    g.osd_h = h / OSD_OS;
    if (g.t_osd)
        p_glDeleteTextures(1, &g.t_osd);
    g.t_osd = make_tex(w, h, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_NEAREST);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RED, GL_UNSIGNED_BYTE, mask);
    free(mask);
}

#include "shadercache.h"

/* lib: an optional source compiled in front of body (upscale.frag). */
static GLuint compile(GLenum type, const char *lib, const char *body, const char *name)
{
    const char *prefix = g.gles ? "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                                  "precision highp usampler2D;\n"
                                : "#version 330 core\n";
    const char *src[3] = {prefix, lib ? lib : "", body};
    GLuint s = p_glCreateShader(type);
    p_glShaderSource(s, 3, src, NULL);
    p_glCompileShader(s);
    GLint ok = 0;
    p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        p_glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "hd2d: %s: compile failed:\n%s\n", name, log);
        p_glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link_vs(const char *vert, const char *lib, const char *frag, const char *name)
{
    uint64_t key = shc_key(vert, lib, frag);
    GLuint kept = shc_get(key);
    shc.done++;
    if (kept)
        return kept;
    shc_progress();
    GLuint vs = compile(GL_VERTEX_SHADER, NULL, vert, name);
    GLuint fs = compile(GL_FRAGMENT_SHADER, lib, frag, name);
    if (!vs || !fs)
        return 0;
    GLuint p = p_glCreateProgram();
    p_glAttachShader(p, vs);
    p_glAttachShader(p, fs);
    if (shc.on)
        shc.hint(p, GL_PROGRAM_BINARY_HINT, 1);
    p_glLinkProgram(p);
    p_glDeleteShader(vs);
    p_glDeleteShader(fs);
    GLint ok = 0;
    p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096];
        p_glGetProgramInfoLog(p, sizeof log, NULL, log);
        fprintf(stderr, "hd2d: %s: link failed:\n%s\n", name, log);
        p_glDeleteProgram(p);
        return 0;
    }
    shc_keep(key, p);
    return p;
}

static GLuint link(const char *lib, const char *frag, const char *name)
{
    return link_vs(hd2d_src_fullscreen_vert, lib, frag, name);
}

static GLuint make_tex(int w, int h, GLint ifmt, GLenum fmt, GLenum type, GLint filter)
{
    GLuint t;
    p_glGenTextures(1, &t);
    p_glBindTexture(GL_TEXTURE_2D, t);
    p_glTexImage2D(GL_TEXTURE_2D, 0, ifmt, w, h, 0, fmt, type, NULL);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

static int fbo_for(GLuint *fbo, const GLuint *tex, int n)
{
    static const GLenum bufs[3] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1,
                                   GL_COLOR_ATTACHMENT2};
    p_glGenFramebuffers(1, fbo);
    p_glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
    for (int k = 0; k < n; k++)
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, bufs[k], GL_TEXTURE_2D, tex[k], 0);
    p_glDrawBuffers(n, bufs);
    int ok = p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return ok ? 0 : -1;
}

static void target_free(target *t)
{
    if (t->fbo)
        p_glDeleteFramebuffers(1, &t->fbo);
    if (t->tex)
        p_glDeleteTextures(1, &t->tex);
    memset(t, 0, sizeof *t);
}

static int target_make(target *t, int w, int h, int fp)
{
    target_free(t);
    t->w = w < 1 ? 1 : w;
    t->h = h < 1 ? 1 : h;
    t->tex = fp ? make_tex(t->w, t->h, (GLint)g.float_fmt, GL_RGBA, g.float_type, GL_LINEAR)
                : make_tex(t->w, t->h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    return fbo_for(&t->fbo, &t->tex, 1);
}

/* One dot drawn with every program, so what the driver leaves for a
   program's first draw is done now and not in the middle of the game. Two
   kinds of sampler on one unit would make the draw an error: each gets its
   own, and its old value back. */
static void warm_programs(void)
{
    p_glBindVertexArray(g.vao);
    p_glBindFramebuffer(GL_FRAMEBUFFER, g.fbo_light);
    p_glViewport(0, 0, 1, 1);
    for (int k = 0; k < P_ALL; k++) {
        if (!g.prog[k])
            continue;
        struct { GLint at, was; } s[16];
        GLint n = 0;
        int ns = 0;
        p_glUseProgram(g.prog[k]);
        p_glGetProgramiv(g.prog[k], 0x8B86 /* GL_ACTIVE_UNIFORMS */, &n);
        for (GLint u = 0; shc.uniform && shc.value && u < n && ns < 16; u++) {
            char name[64];
            GLint size = 0;
            GLenum type = 0;
            shc.uniform(g.prog[k], (GLuint)u, sizeof name, NULL, &size, &type, name);
            int sampler = (type >= 0x8B5D && type <= 0x8B64) || (type >= 0x8DC0 && type <= 0x8DD8);
            GLint at = sampler ? p_glGetUniformLocation(g.prog[k], name) : -1;
            if (at < 0)
                continue;
            s[ns].at = at;
            shc.value(g.prog[k], at, &s[ns].was);
            p_glUniform1i(at, 15 - ns++);
        }
        p_glDrawArrays(GL_TRIANGLES, 0, 3);
        while (ns--)
            p_glUniform1i(s[ns].at, s[ns].was);
    }
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    p_glFinish();
    while (p_glGetError() != GL_NO_ERROR) {
    }
}

int hd2d_init(int gles)
{
    memset(&g, 0, sizeof g);
    g.gles = gles;
    g.focus_y = 0.55f;
    if (load_gl())
        return -1;
    fprintf(stderr, "hd2d: %s / %s / %s\n", p_glGetString(GL_VENDOR), p_glGetString(GL_RENDERER),
            p_glGetString(GL_VERSION));
    prof_init(gles);
    shc_init(P_ALL);
    uint64_t t0 = SDL_GetPerformanceCounter();

    /* up: the pass reads the picture, so upscale.frag goes in front. */
    static const struct { const char *src, *name; int up; } fs[P_COUNT] = {
        [P_EMIT] = {hd2d_src_emit_frag, "emit.frag", 0},
        [P_LIGHT] = {hd2d_src_light_frag, "light.frag", 0},
        [P_COC] = {hd2d_src_coc_frag, "coc.frag", 1},
        [P_DOFBLUR] = {hd2d_src_dofblur_frag, "dofblur.frag", 0},
        [P_BRIGHT] = {hd2d_src_bright_frag, "bright.frag", 1},
        [P_GAUSS] = {hd2d_src_gauss_frag, "gauss.frag", 0},
        [P_FINAL] = {hd2d_src_final_frag, "final.frag", 1},
    };
    for (int k = 0; k < P_COUNT; k++)
        if (!(g.prog[k] = link(fs[k].up ? hd2d_src_upscale_frag : NULL, fs[k].src, fs[k].name)))
            return -1;

    p_glGenVertexArrays(1, &g.vao);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glPixelStorei(GL_PACK_ALIGNMENT, 1);

    g.t_color = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    g.t_layer = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE,
                         GL_NEAREST);
    g.t_behind = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    g.t_blayer = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE,
                          GL_NEAREST);

    /* Half-float targets where they render (desktop GL 3.3 always; ES 3.0
       with EXT_color_buffer_float), else 8-bit. */
    g.float_fmt = GL_RGBA16F;
    g.float_type = GL_HALF_FLOAT;
    g.t_lit = make_tex(SCHED_WIDTH, SCHED_HEIGHT, (GLint)g.float_fmt, GL_RGBA, g.float_type,
                       GL_LINEAR);
    g.t_mat = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    g.t_back = make_tex(SCHED_WIDTH, SCHED_HEIGHT, (GLint)g.float_fmt, GL_RGBA, g.float_type,
                        GL_LINEAR);
    GLuint lt[3] = {g.t_lit, g.t_mat, g.t_back};
    if (fbo_for(&g.fbo_light, lt, 3)) {
        fprintf(stderr, "hd2d: half-float targets not renderable: using RGBA8\n");
        p_glDeleteFramebuffers(1, &g.fbo_light);
        p_glDeleteTextures(1, &g.t_lit);
        p_glDeleteTextures(1, &g.t_back);
        g.float_fmt = GL_RGBA8;
        g.float_type = GL_UNSIGNED_BYTE;
        g.t_lit = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        g.t_back = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        lt[0] = g.t_lit;
        lt[2] = g.t_back;
        if (fbo_for(&g.fbo_light, lt, 3)) {
            fprintf(stderr, "hd2d: cannot make the lighting target\n");
            return -1;
        }
    }
    for (int k = 0; k < 2; k++)
        if (target_make(&g.emit[k], SCHED_WIDTH / 4, SCHED_HEIGHT / 4, 1)) {
            fprintf(stderr, "hd2d: cannot make the light map\n");
            return -1;
        }
    GLenum err = p_glGetError();
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "hd2d: GL error 0x%x during setup\n", err);
        return -1;
    }
    pack_textures_init();   /* port */
    err = p_glGetError();
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "hd2d: GL error 0x%x making the pack textures\n", err);
        return -1;
    }
    g.ready = 1;
    /* The 3D diorama: optional (its preset falls back to the 2D path). */
    if (s3d_init()) {
        fprintf(stderr, "hd2d: the 3D diorama is unavailable here\n");
        while (p_glGetError() != GL_NO_ERROR) {
        }
    }
    warm_programs();
    shc_write();
    fprintf(stderr, "hd2d: %d programs ready in %.0f ms (%d compiled, %d kept from before)\n", shc.done,
            (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency(),
            shc.compiled, shc.done - shc.compiled);
    return 0;
}

void hd2d_set_shader_cache(const char *path)
{
    free(shc.path);
    shc.path = path ? malloc(strlen(path) + 1) : NULL;
    if (shc.path)
        strcpy(shc.path, path);
}

/* Drivers (Mesa among them) build a program's final GPU code at its first
   draw, and the window-size targets are made on the first render: done on
   frame 1 that is a stall long enough to drain the audio queue. One
   throwaway render of a blank frame per preset forces both here, before
   any audio is queued. The eased state is put back, so the first real
   frame is as it would have been. */
void hd2d_warmup(int ow, int oh)
{
    if (!g.ready)
        return;
    static uint8_t blank[SCHED_WIDTH * SCHED_HEIGHT * 4], blank_layers[SCHED_WIDTH * SCHED_HEIGHT];
    float d = dark_amt, f = field_amt, fy = g.focus_y;
    unsigned fr = g.frame;
    int keep = cur_preset;
    int order[2] = {keep, HD2D_FULL};
    for (int k = 0; k < (keep == HD2D_FULL ? 1 : 2); k++) {
        cur_preset = order[k];
        hd2d_render(blank, blank_layers, blank, blank_layers, NULL, ow, oh, 0);
    }
    cur_preset = keep;
    p_glFinish();
    dark_amt = d;
    field_amt = f;
    g.focus_y = fy;
    g.frame = fr;
}

void hd2d_shutdown(void)
{
    if (!g.ready)
        return;
    if (prof.f) {
        for (int k = 1; k <= PROF_RING; k++)
            prof_flush((prof.slot + k) % PROF_RING);
        prof.del(PROF_RING * PROF_MARKS, &prof.q[0][0]);
        fclose(prof.f);
        prof.f = NULL;
    }
    target *ts[] = {&g.half[0], &g.half[1], &g.fgh[0], &g.fgh[1],
                    &g.quarter[0], &g.quarter[1], &g.eighth[0], &g.eighth[1], &g.soft[0],
                    &g.soft[1], &g.out, &g.emit[0], &g.emit[1], &g.held};
    for (size_t k = 0; k < sizeof ts / sizeof *ts; k++)
        target_free(ts[k]);
    GLuint fbos[3] = {g.fbo_quarter, g.fbo_dof[0], g.fbo_dof[1]};
    p_glDeleteFramebuffers(3, fbos);
    GLuint tex[7] = {g.t_color, g.t_layer, g.t_behind, g.t_blayer, g.t_lit, g.t_mat, g.t_back};
    p_glDeleteTextures(7, tex);
    GLuint ptex[4] = {g.t_pack_atlas, g.t_pack_rects, g.t_pack_map, g.t_pack_lut};   /* port */
    p_glDeleteTextures(4, ptex);
    g.pack_entries = 0;
    if (g.t_osd)
        p_glDeleteTextures(1, &g.t_osd);
    if (g.t_text)   /* port: HD text */
        p_glDeleteTextures(1, &g.t_text);
    p_glDeleteFramebuffers(1, &g.fbo_light);
    for (int k = 0; k < P_ALL; k++)
        p_glDeleteProgram(g.prog[k]);
    p_glDeleteVertexArrays(1, &g.vao);
    s3d_shutdown();
    g.ready = 0;
}

/* The picture's rectangle inside the output, top-left origin. In the wide
   view (wide_now) that is all of it, and the console's own picture, for
   the text boxes, a rectangle ui_w wide in its middle. */
static int wide_now, ui_x, ui_w;
static const double pixel_aspect = (SCHED_WIDTH * 8.0 / 7.0) / SCHED_HEIGHT;

static void picture_rect(int ow, int oh, int *x, int *y, int *w, int *h)
{
    double aspect = wide_now && (double)ow / oh > pixel_aspect ? (double)ow / oh
                    : aspect_mode == HD2D_ASPECT_PIXEL || aspect_mode == HD2D_ASPECT_WIDE
                        ? pixel_aspect
                    : aspect_mode == HD2D_ASPECT_STRETCH ? (double)ow / oh
                                                         : 4.0 / 3.0;
    *h = oh;
    *w = (int)lround(oh * aspect);
    if (*w > ow) {
        *w = ow;
        *h = (int)lround(ow / aspect);
    }
    *x = (ow - *w) / 2;
    *y = (oh - *h) / 2;
    ui_w = wide_now ? (int)lround(*h * pixel_aspect) : *w;
    ui_w = ui_w > *w ? *w : ui_w;
    ui_x = (*w - ui_w) / 2;
}

static int resize(int ow, int oh, int pw, int ph)
{
    if (pw != g.pic_w || ph != g.pic_h) {
        g.pic_w = pw;
        g.pic_h = ph;
        int ok = 1;
        for (int k = 0; k < 2; k++) {
            ok &= !target_make(&g.half[k], pw / 2, ph / 2, 1);
            ok &= !target_make(&g.fgh[k], pw / 2, ph / 2, 1);
            ok &= !target_make(&g.quarter[k], pw / 4, ph / 4, 1);
            ok &= !target_make(&g.eighth[k], pw / 8, ph / 8, 1);
            ok &= !target_make(&g.soft[k], pw / 8, ph / 8, 1);
        }
        /* Two-target framebuffers for passes 3 and 4a. */
        GLuint fbos[3] = {g.fbo_quarter, g.fbo_dof[0], g.fbo_dof[1]};
        if (g.fbo_quarter)
            p_glDeleteFramebuffers(3, fbos);
        GLuint two[2] = {g.quarter[0].tex, g.quarter[1].tex};
        ok &= !fbo_for(&g.fbo_quarter, two, 2);
        for (int k = 0; k < 2; k++) {
            two[0] = g.half[k].tex;
            two[1] = g.fgh[k].tex;
            ok &= !fbo_for(&g.fbo_dof[k], two, 2);
        }
        if (!ok) {
            fprintf(stderr, "hd2d: cannot make %dx%d targets\n", pw, ph);
            return -1;
        }
    }
    if (ow != g.out_w || oh != g.out_h) {
        g.out_w = ow;
        g.out_h = oh;
        if (target_make(&g.out, ow, oh, 0)) {
            fprintf(stderr, "hd2d: cannot make the %dx%d output target\n", ow, oh);
            return -1;
        }
    }
    return 0;
}

/* Uniform location, cached: names are string literals, so the pointer is
   the key. */
static GLint U(int prog, const char *name)
{
    enum { N = sizeof g.uloc / sizeof *g.uloc };
    unsigned h = (unsigned)(((uintptr_t)name >> 2) * 2654435761u + (unsigned)prog * 40503u) % N;
    for (int probe = 0; probe < N; probe++, h = (h + 1) % N) {
        if (g.uloc[h].name == name && g.uloc[h].prog == prog)
            return g.uloc[h].loc;
        if (!g.uloc[h].name) {
            g.uloc[h].name = name;
            g.uloc[h].prog = prog;
            return g.uloc[h].loc = p_glGetUniformLocation(g.prog[prog], name);
        }
    }
    return p_glGetUniformLocation(g.prog[prog], name);
}

static void bind_tex(int unit, GLuint tex)
{
    p_glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
    p_glBindTexture(GL_TEXTURE_2D, tex);
}

static void draw_to(GLuint fbo, int w, int h)
{
    p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    p_glViewport(0, 0, w, h);
    p_glDrawArrays(GL_TRIANGLES, 0, 3);
}

/* Separable Gaussian: src -> tmp (H) -> dst (V). */
static void gauss(const target *src, target *tmp, target *dst)
{
    p_glUseProgram(g.prog[P_GAUSS]);
    p_glUniform1i(U(P_GAUSS, "uSrc"), 0);
    bind_tex(0, src->tex);
    p_glUniform2f(U(P_GAUSS, "uDir"), 1.0f / src->w, 0.0f);
    draw_to(tmp->fbo, tmp->w, tmp->h);
    bind_tex(0, tmp->tex);
    p_glUniform2f(U(P_GAUSS, "uDir"), 0.0f, 1.0f / tmp->h);
    draw_to(dst->fbo, dst->w, dst->h);
}

/* The upscale's inputs (upscale.frag) for a pass that reads the picture:
   the source-size targets on units 0-2; in the 3D path (scene3d_pic.frag)
   the 3D render's picture-size ones. */
static int pic3d;

static void bind_picture(int prog, int pw, int ph, float tilt)
{
    p_glUniform1i(U(prog, "uLit"), 0);
    p_glUniform1i(U(prog, "uLitBack"), 1);
    p_glUniform1i(U(prog, "uMat"), 2);
    p_glUniform2f(U(prog, "uScale"), (float)pw / SCHED_WIDTH, (float)ph / SCHED_HEIGHT);
    p_glUniform2f(U(prog, "uPic"), (float)pw, (float)ph);
    p_glUniform3f(U(prog, "uTilt"), 0.5f, g.focus_y, tilt);
    /* The 3D picture (scene3d_pic.frag): below a render scale of 1, EASU's
       picture and the render-size targets for the depth and material. */
    bind_tex(0, pic3d ? (g.s3.scaled ? g.s3.t_up : g.s3.t_color) : g.t_lit);
    bind_tex(1, pic3d ? g.s3.t_color : g.t_back);
    bind_tex(2, pic3d ? g.s3.t_mat : g.t_mat);
    if (pic3d) {   /* the ambient occlusion (unit 14) at the native render scale (else
                      EASU applied it), not for the bloom source; sharpening off
                      (the final pass turns it on) */
        p_glUniform1i(U(prog, "uUp"), g.s3.scaled);
        p_glUniform1i(U(prog, "uPicDepth"), debug_view == HD2D_DEBUG_DEPTH);
        p_glUniform1i(U(prog, "uAoTex"), 14);
        p_glUniform1f(U(prog, "uAo"), g.s3.scaled || prog == P3_BRIGHT ? 0.0f : g.s3.ao_amt);
        p_glUniform2f(U(prog, "uSharp"), 0.0f, 0.0f);
        bind_tex(14, g.s3.ao[0].tex ? g.s3.ao[0].tex : g.t_mat);
    }
    /* port: asset packs, units 10-13 (always valid textures there: the
       samplers' types differ from unit 0's) */
    p_glUniform1i(U(prog, "uPack"), g.pack_on && !pic3d);   /* the map is 2D */
    p_glUniform1i(U(prog, "uPackMap"), 10);
    p_glUniform1i(U(prog, "uPackRects"), 11);
    p_glUniform1i(U(prog, "uPackAtlas"), 12);
    p_glUniform1i(U(prog, "uPackBehind"), 13);
    p_glUniform2f(U(prog, "uPackParams"), 0.0f, (float)g.pack_have_behind);
    bind_tex(10, g.t_pack_map);
    bind_tex(11, g.t_pack_rects);
    p_glActiveTexture(GL_TEXTURE0 + 12);
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, g.t_pack_atlas);
    bind_tex(13, g.t_behind);
}

/* Bloom source from a smaller target (threshold < 0: a plain copy). */
static void bright(const target *src, target *dst, float threshold)
{
    p_glUseProgram(g.prog[P_BRIGHT]);
    p_glUniform1i(U(P_BRIGHT, "uFromPicture"), 0);
    p_glUniform1i(U(P_BRIGHT, "uSrc"), 3);
    p_glUniform1i(U(P_BRIGHT, "uMat"), 2);
    p_glUniform1f(U(P_BRIGHT, "uThreshold"), threshold);
    bind_tex(3, src->tex);
    bind_tex(2, g.t_mat);
    draw_to(dst->fbo, dst->w, dst->h);
}

/* Scene analysis on the CPU: which z level is UI, how much of the screen
   is UI (menus), and where the actors are (the focus line). */
static void analyze(const uint8_t *bgrx, const uint8_t *layers, const sched_ppu_state *st,
                    int *ui_z, float *ui_frac, float *field_frac, float *focus_target,
                    float *mean_luma)
{
    /* Mean brightness of the picture, every 4th pixel: channel sums in
       integers, weighted once at the end. */
    uint32_t sb = 0, sg = 0, sr = 0;
    for (int k = 0; k < SCHED_WIDTH * SCHED_HEIGHT; k += 4) {
        sb += bgrx[k * 4];
        sg += bgrx[k * 4 + 1];
        sr += bgrx[k * 4 + 2];
    }
    double lsum = 0.114 * sb + 0.587 * sg + 0.299 * sr;
    *mean_luma = (float)(lsum / (SCHED_WIDTH * SCHED_HEIGHT / 4) / 255.0);

    /* Weight actors near the middle: the camera follows the lead. */
    static float colw[SCHED_WIDTH];
    if (colw[0] == 0.0f)
        for (int x = 0; x < SCHED_WIDTH; x++) {
            double dx = (x - SCHED_WIDTH / 2) / (double)(SCHED_WIDTH / 2);
            colw[x] = (float)(1.0 / (1.0 + 4.0 * dx * dx));
        }
    /* What each layer byte counts as, packed so one add per pixel counts
       all three: UI in bits 0-10, ground and foreground planes in 11-21,
       actors in 22-31 (a row has at most 256 of each); and the actor mask
       as a float, for the weighted sum. */
    *ui_z = st && st->mode == 1 && st->bg3_priority ? 15 : -1;
    flat_turned = st && st->mode == 7;
    uint32_t pack[256];
    float actor[256];
    for (int v = 0; v < 256; v++) {
        int l = v & 7, z = v >> 4;
        pack[v] = *ui_z >= 0 && z == *ui_z && l < 4 ? 1u : l < 4 && z >= 4 ? 1u << 11
                  : l == 4 || l == 6 ? 1u << 22 : 0u;
        actor[v] = pack[v] == 1u << 22 ? 1.0f : 0.0f;
    }
    long n[4] = {0};
    double ysum = 0, wsum = 0;
    for (int y = 0; y < SCHED_HEIGHT; y++) {
        const uint8_t *row = layers + y * SCHED_WIDTH;
        uint32_t acc = 0;
        float r0 = 0, r1 = 0;   /* two sums: half the chain of dependent adds */
        for (int x = 0; x < SCHED_WIDTH; x += 2) {
            acc += pack[row[x]] + pack[row[x + 1]];
            r0 += colw[x] * actor[row[x]];
            r1 += colw[x + 1] * actor[row[x + 1]];
        }
        float rw = r0 + r1;
        n[1] += acc & 0x7ff;
        n[2] += acc >> 11 & 0x7ff;
        n[3] += acc >> 22;
        ysum += (double)rw * y;
        wsum += rw;
    }
    *ui_frac = (float)n[1] / (SCHED_WIDTH * SCHED_HEIGHT);
    *field_frac = (float)n[2] / (SCHED_WIDTH * SCHED_HEIGHT);
    *focus_target = n[3] > 24 ? (float)(ysum / wsum / SCHED_HEIGHT) : 0.55f;
}

/* 1: light, at the console's size (the 2D path). */
static void light_pass(const settings *s, int ui_z, float scene_amt)
{
    p_glUseProgram(g.prog[P_LIGHT]);
    p_glUniform1i(U(P_LIGHT, "uColor"), 0);
    p_glUniform1i(U(P_LIGHT, "uLayer"), 1);
    p_glUniform1i(U(P_LIGHT, "uUiZ"), ui_z);
    float a = s->effects ? scene_amt : 0.0f;
    p_glUniform4f(U(P_LIGHT, "uAmount"), s->relief * a, s->shadow * a, s->ao * a, s->rim * a);
    p_glUniform4f(U(P_LIGHT, "uAmount2"), s->haze * a, s->point_light * a * (0.25f + 0.75f * dark_amt),
                  0, 0);
    p_glUniform1i(U(P_LIGHT, "uLightMap"), 2);
    p_glUniform1i(U(P_LIGHT, "uBehind"), 3);
    p_glUniform1i(U(P_LIGHT, "uBLayer"), 4);
    p_glUniform1i(U(P_LIGHT, "uBox"), 5);
    p_glUniform1i(U(P_LIGHT, "uBoxOn"), boxes && g.s3.t_box && !ui_mode);
    bind_tex(5, g.s3.t_box ? g.s3.t_box : g.t_layer);
    bind_tex(2, g.emit[0].tex);
    p_glUniform3f(U(P_LIGHT, "uLightDir"), -0.5f, -0.65f, 0.58f);
    p_glUniform3f(U(P_LIGHT, "uKey"), 0.55f, 0.51f, 0.44f);
    p_glUniform3f(U(P_LIGHT, "uAmbient"), 0.47f, 0.5f, 0.58f);
    p_glUniform3f(U(P_LIGHT, "uHaze"), 0.75f, 0.82f, 0.95f);
    p_glUniform2i(U(P_LIGHT, "uShadowOffset"), 3, 4);
    p_glUniform1f(U(P_LIGHT, "uForm"), flat_turned && g.s3.scene ? figure_light * a : 0.0f);
    p_glUniform1f(U(P_LIGHT, "uShine"), flat_turned && g.s3.scene ? figure_light * a : 0.0f);
    draw_to(g.fbo_light, SCHED_WIDTH, SCHED_HEIGHT);
    prof_mark("light");
}

/* 2-5: the passes that read the picture, from the 2D path's source-size
   targets or (threeD) the 3D render's; with blend in (0, 1) the final
   pass is mixed over what is already there by that much (crossfade). */
static void post(const settings *s, int px, int py, int pw, int ph, int ow, int oh, int offscreen,
                 float tilt, float dof_tilt, float dof_depth, float osd_alpha, int threeD,
                 float blend)
{
    int pc = threeD ? P3_COC : P_COC, pb = threeD ? P3_BRIGHT : P_BRIGHT,
        pf = threeD ? P3_FINAL : P_FINAL;
    pic3d = threeD;
    const float fore_depth = 0.22f;   /* light.frag's depthOf(C_FORE) */
    /* What is out of focus: a strip along the top and one along the foot. */
    const float BLUR_STRIP = 1.0f / 12, mid = 0.5f, band = 0.5f - BLUR_STRIP;
    dof_tilt *= side_px && !threeD && px > 0 ? 0.0f : user_blur;   /* (one picture from side to side) */
    dof_depth *= threeD && lens_off ? 0.0f : user_blur;
    float lens = threeD ? dof_depth : 0.0f;   /* (its blur setting is in it) */
    dof_depth = threeD ? dof_depth : 0.0f;
    if (s->effects && threeD) {
        /* 3: the lens. */
        float R = 0.013f * (float)ph * (s->bloom_quarter_only ? 0.75f : 1.0f);   /* half-size texels */
        p_glUseProgram(g.prog[P3_LENSPREP]);
        bind_picture(P3_LENSPREP, pw, ph, tilt);
        p_glUniform3f(U(P3_LENSPREP, "uLens"), 3.2f * g.s3.lens * lens, 0.045f, 1.6f);
        p_glUniform2f(U(P3_LENSPREP, "uFoot"), BLUR_STRIP, 0.2f);
        draw_to(g.fbo_dof[0], g.half[0].w, g.half[0].h);
        p_glUseProgram(g.prog[P3_LENS]);
        p_glUniform1i(U(P3_LENS, "uSrc"), 0);
        p_glUniform1i(U(P3_LENS, "uFg"), 1);
        p_glUniform3f(U(P3_LENS, "uDisc"), R, s->bloom_quarter_only ? 32.0f : 72.0f, 1.0f);
        for (int k = 0; k < 2; k++) {
            p_glUniform1i(U(P3_LENS, "uStep"), k + 1);
            bind_tex(0, g.half[k].tex);
            bind_tex(1, g.fgh[k].tex);
            draw_to(g.fbo_dof[1 - k], g.half[1 - k].w, g.half[1 - k].h);
        }
        prof_mark("dof");
    } else if (s->effects) {
        /* 3: blur amount, then the variable blur, H and V, both planes. */
        p_glUseProgram(g.prog[pc]);
        bind_picture(pc, pw, ph, tilt);
        p_glUniform4f(U(pc, "uFocus"), mid, band, BLUR_STRIP, 0.5f);
        p_glUniform3f(U(pc, "uDof"), dof_tilt, dof_depth, fore_depth);
        draw_to(g.fbo_dof[0], g.half[0].w, g.half[0].h);
        prof_mark("coc");

        p_glUseProgram(g.prog[P_DOFBLUR]);
        p_glUniform1i(U(P_DOFBLUR, "uSrc"), 0);
        p_glUniform1i(U(P_DOFBLUR, "uFg"), 1);
        p_glUniform4f(U(P_DOFBLUR, "uFocus"), mid, band, BLUR_STRIP, 0.5f);
        p_glUniform3f(U(P_DOFBLUR, "uDof"), dof_tilt, dof_depth, fore_depth);
        float radius = s->dof_radius * (float)ph / 1080.0f * 2.0f;
        p_glUniform1f(U(P_DOFBLUR, "uRadius"), radius);
        bind_tex(0, g.half[0].tex);
        bind_tex(1, g.fgh[0].tex);
        p_glUniform2f(U(P_DOFBLUR, "uDir"), 1.0f / g.half[0].w, 0.0f);
        draw_to(g.fbo_dof[1], g.half[1].w, g.half[1].h);
        bind_tex(0, g.half[1].tex);
        bind_tex(1, g.fgh[1].tex);
        p_glUniform2f(U(P_DOFBLUR, "uDir"), 0.0f, 1.0f / g.half[1].h);
        draw_to(g.fbo_dof[0], g.half[0].w, g.half[0].h);
        prof_mark("dof");
    }
    /* 4: bloom, two levels, and the side fill: a soft copy of the
       picture, only made when the picture leaves part of the output
       uncovered. One pass reads the picture for both: quarter[0] gets the
       bloom source, quarter[1] the plain copy. */
    int sides = ui_mode || (s->scene3d && !(g.frame & 7)) || ((px > 0 || py > 0) &&
                /* the deck look: only where the bars are over 20% of the width */
                (!s->side_fill_wide_only || (ow - pw) * 5 > ow));
    if (s->effects || sides) {
        p_glUseProgram(g.prog[pb]);
        bind_picture(pb, pw, ph, tilt);
        p_glUniform1i(U(pb, "uFromPicture"), 1);
        p_glUniform1i(U(pb, "uSrc"), 3);
        bind_tex(3, g.t_mat);   /* unused here, but a valid texture */
        p_glUniform1f(U(pb, "uThreshold"), s->effects ? s->bloom_threshold : -1.0f);
        draw_to(g.fbo_quarter, g.quarter[0].w, g.quarter[0].h);
    }
    if (s->effects) {
        /* quarter[1] is the blur's scratch target, so the soft copy is
           taken from it first. */
        if (sides)
            bright(&g.quarter[1], &g.soft[0], -1.0f);
        gauss(&g.quarter[0], &g.quarter[1], &g.quarter[0]);
        if (!s->bloom_quarter_only) {
            bright(&g.quarter[0], &g.eighth[0], -1.0f);
            gauss(&g.eighth[0], &g.eighth[1], &g.eighth[0]);
        }
        prof_mark("bloom");
    } else if (sides) {
        bright(&g.quarter[1], &g.soft[0], -1.0f);
    }
    if (sides) {
        gauss(&g.soft[0], &g.soft[1], &g.soft[0]);
        gauss(&g.soft[0], &g.soft[1], &g.soft[0]);
        gauss(&g.soft[0], &g.soft[1], &g.soft[0]);
        prof_mark("side");
    }
    int side_fill = sides && (px > 0 || py > 0);

    /* 5: final, with the on-screen message if any. */
    p_glUseProgram(g.prog[pf]);
    bind_picture(pf, pw, ph, tilt);
    {
        float scale = (float)(ph / 180 > 2 ? ph / 180 : 2);   /* 6x at 1080p */
        p_glUniform1i(U(pf, "uOsd"), 7);
        bind_tex(7, g.t_osd ? g.t_osd : g.t_mat);
        p_glUniform4f(U(pf, "uOsdRect"), px + scale * 4, py + scale * 4, g.osd_w * scale,
                      g.osd_h * scale);
        p_glUniform1f(U(pf, "uOsdAlpha"), g.t_osd ? osd_alpha : 0.0f);
    }
    {   /* port: HD text, over the picture where its console pixels are */
        text_upload();
        int on = text_ov.rgba && g.t_text && !debug_view;
        p_glUniform1i(U(pf, "uText"), 15);
        bind_tex(15, on ? g.t_text : g.t_mat);
        p_glUniform4f(U(pf, "uTextRect"), px + ui_x + text_ov.x * ui_w / SCHED_WIDTH,
                      py + text_ov.y * ph / SCHED_HEIGHT, text_ov.cw * ui_w / SCHED_WIDTH,
                      text_ov.ch * ph / SCHED_HEIGHT);
        p_glUniform1i(U(pf, "uTextOn"), on);
        p_glUniform1f(U(pf, "uGlass"), ui_mode == 1 ? 0.85f : 0.0f);
        p_glUniform2f(U(pf, "uPage"), g.page_amt, g.have_held ? 1.0f : 0.0f);
    }
    p_glUniform1i(U(pf, "uDof"), 3);
    p_glUniform1i(U(pf, "uBloomA"), 4);
    p_glUniform1i(U(pf, "uBloomB"), 5);
    p_glUniform1i(U(pf, "uSoft"), 6);
    p_glUniform1i(U(pf, "uOrig"), 8);
    p_glUniform1i(U(pf, "uFgDof"), 9);
    bind_tex(3, g.half[0].tex);
    bind_tex(4, g.quarter[0].tex);
    bind_tex(5, s->bloom_quarter_only ? g.quarter[0].tex : g.eighth[0].tex);
    bind_tex(6, g.soft[0].tex);
    /* (uHeld takes uOrig's place, which only the split debug view reads.) */
    p_glUniform1i(U(pf, "uHeld"), 8);
    bind_tex(8, g.have_held && g.page_amt > 0.0f ? g.held.tex : g.t_color);
    bind_tex(9, g.fgh[0].tex);
    p_glUniform4f(U(pf, "uFocus"), mid, band, BLUR_STRIP, 0.5f);
    p_glUniform3f(U(pf, "uDof3"), dof_tilt, dof_depth, fore_depth);
    p_glUniform1i(U(pf, "uLens"), threeD);
    p_glUniform4f(U(pf, "uRect"), (float)px, (float)py, (float)pw, (float)ph);
    p_glUniform2f(U(pf, "uOut"), (float)ow, (float)oh);
    p_glUniform1i(U(pf, "uFlip"), offscreen ? 0 : 1);
    p_glUniform1f(U(pf, "uOne"), threeD ? one_color : 0.0f);
    p_glUniform4f(U(pf, "uGrade"), s->bloom, s->exposure, s->saturation, s->vignette);
    p_glUniform4f(U(pf, "uGrade2"), s->grain, s->split, s->contrast, (float)s->effects);
    p_glUniform2f(U(pf, "uCurve"), threeD ? 1.50f - 0.20f * low_light : 0.0f, 0.34f - 0.17f * low_light);
    p_glUniform3f(U(pf, "uShadowTint"), 0.92f, 0.98f, 1.08f);
    p_glUniform3f(U(pf, "uHighTint"), 1.06f, 1.0f, 0.9f);
    float white[2];
    white_out(white);
    p_glUniform2f(U(pf, "uWhite"), white[0], white[1]);
    p_glUniform1i(U(pf, "uFill"), fills && !threeD && px > 0 && aspect_mode == HD2D_ASPECT_WIDE);
    p_glUniform1i(U(pf, "uWiped"), threeD && wipe);   /* (the console's own picture has it in it) */
    if (threeD && wipe) {
        float v[112][3] = {{0}};
        for (int k = 0; k < 112; k++)
            for (int i = 0; i < 2; i++)
                v[k][i] = (float)wipe[2 * k][i] / SCHED_WIDTH;
        p_glUniform3fv(U(pf, "uWipe"), 112, v[0]);
    }
    p_glUniform1f(U(pf, "uSideDim"), side_fill && !flat_pic ? s->side_dim : 0.0f);
    int wide_ = side_px && !threeD && px > 0;
    p_glUniform1f(U(pf, "uSideW"), wide_ ? (float)SCHED_SIDE : 0.0f);
    p_glUniform1f(U(pf, "uSideIn"), (float)SCHED_SIDE_IN);
    p_glUniform1i(U(pf, "uSides"), 14);
    if (wide_) {
        if (!t_sides)
            t_sides = make_tex(2 * SCHED_SIDE, SCHED_HEIGHT, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        bind_tex(14, t_sides);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2 * SCHED_SIDE, SCHED_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, side_px);
    } else if (!threeD)
        bind_tex(14, g.t_mat);
    p_glUniform1f(U(pf, "uTime"), (float)(g.frame % 997) / 997.0f);
    p_glUniform1i(U(pf, "uDebug"), debug_view);
    if (threeD) {
        /* Sharpening (scene3d_pic.frag): RCAS after EASU, CAS at the
           native render scale; neither in the debug views. */
        float sh = user_sharpen >= 0.0f ? user_sharpen : g.s3.scaled ? 0.5f : 0.0f;
        if (debug_view || sh <= 0.0f || !s->effects)
            p_glUniform2f(U(pf, "uSharp"), 0.0f, 0.0f);
        else if (g.s3.scaled)
            p_glUniform2f(U(pf, "uSharp"), 2.0f, sh);   /* FsrRcasCon: exp2(-stops) */
        else   /* CasSetup's peak */
            p_glUniform2f(U(pf, "uSharp"), 1.0f, -1.0f / (8.0f + (5.0f - 8.0f) * sh));
    }
    if (blend > 0.0f && blend < 1.0f) {
        p_glEnable(GL_BLEND);
        p_glBlendColor(0.0f, 0.0f, 0.0f, blend);
        p_glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
    }
    draw_to(offscreen ? g.out.fbo : 0, ow, oh);
    p_glDisable(GL_BLEND);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    pic3d = 0;
    prof_mark(threeD ? "s3d_final" : "final");
}

/* ---- the 3D diorama (scene3d.h) ----
   Map views the game describes (hd2d_set_scene) are drawn as geometry:
   a shadow map from the key light, the surfaces into a picture-size
   target with real depth (color, depth for the depth of field in alpha,
   material), the console frame's UI over them, then the 2D path's depth
   of field, bloom and grade (post) read that target through
   scene3d_pic.frag. Anything else (battles, menus, the world map, mode 7,
   a game with no scene) is the 2D path; between the two, both are drawn
   and crossfaded. */

#define S3D_SHADOW_SIZE 4096
enum { COVER_W = 384, COVER_H = 256 };   /* the world map's clouds seen from above (cover_update) */
#define S3D_FADE_STEP   0.125f   /* 8 frames */
#define S3D_AO_RADIUS   12.0f    /* ambient occlusion's reach, map px (a cell is 16) */

static float try_ground = 1;   /* 0: the ground throws no light on who stands there */
static float try_torch = -1;   /* degrees round this one of the people */
static int try_whom;
static void s3d_params_init(void)
{
    g.s3.tilt = user_tilt;   /* degrees from looking straight down (40; port: hd2d_set_camera) */
    g.s3.fov = 30.0f;    /* vertical field of view */
    g.s3.fit = 1;
    g.s3.zoom = user_zoom;   /* 1: the console's 256 px across at the focus (0.75) */
    g.s3.hmax = 3;       /* wall height cap, cells */
    g.s3.stretch = -1.0f;   /* sprites: < 0 picks the scale that keeps their proportions */
    g.s3.ao_radius = S3D_AO_RADIUS;
    g.s3.wtilt = user_wtilt;   /* the world map's camera (port: hd2d_set_world_camera) */
    g.s3.wzoom = user_wzoom;
    g.s3.marks = 0;      /* world map entrance marks */
    g.s3.clouds = g.s3.rays = g.s3.bounce = g.s3.water = g.s3.lava = g.s3.lamps = g.s3.fx = g.s3.rooms = g.s3.seams = g.s3.lens = 1.0f;
    g.s3.weather = g.s3.life = g.s3.storm = 1.0f;
    /* CT_HD2D_3D=tilt=40,fov=30,zoom=0.75,hmax=3,stretch=1.2,aoradius=12 overrides them,
       and wtilt=,wzoom=,marks=1 for the world map. */
    const char *e = getenv("CT_HD2D_3D");
    for (const char *p = e; p && *p;) {
        char key[16];
        float v;
        int n = 0;
        if (sscanf(p, "%15[a-z]=%f%n", key, &v, &n) == 2 && n > 0) {
            if (!strcmp(key, "tilt")) g.s3.tilt = v < 0 ? 0 : v > 80 ? 80 : v;
            else if (!strcmp(key, "fov")) g.s3.fov = v < 5 ? 5 : v > 90 ? 90 : v;
            else if (!strcmp(key, "zoom")) g.s3.zoom = v < 0.25f ? 0.25f : v > 4 ? 4 : v;
            else if (!strcmp(key, "hmax")) g.s3.hmax = (int)v;
            else if (!strcmp(key, "camx")) g.s3.look[0] = v;   /* a fixed place, map px (to look at maps) */
            else if (!strcmp(key, "fit")) g.s3.fit = v;
            else if (!strcmp(key, "camlog")) g.s3.camlog = (int)v;   /* where the console's view lands in this one */
            else if (!strcmp(key, "camy")) g.s3.look[1] = v;
            else if (!strcmp(key, "stretch")) g.s3.stretch = v < 0.5f ? 0.5f : v > 2 ? 2 : v;
            else if (!strcmp(key, "aoradius")) g.s3.ao_radius = v < 2 ? 2 : v > 48 ? 48 : v;
            else if (!strcmp(key, "wtilt")) g.s3.wtilt = v < 0 ? 0 : v > 80 ? 80 : v;
            else if (!strcmp(key, "wzoom")) g.s3.wzoom = v < 0.25f ? 0.25f : v > 4 ? 4 : v;
            else if (!strcmp(key, "marks")) g.s3.marks = v != 0;
            else if (!strcmp(key, "clouds")) g.s3.clouds = v;   /* the light, 0: off, 1: as it is */
            else if (!strcmp(key, "rays")) g.s3.rays = v;
            else if (!strcmp(key, "bounce")) g.s3.bounce = v;
            else if (!strcmp(key, "seams")) g.s3.seams = v;
            else if (!strcmp(key, "water")) g.s3.water = v;
            else if (!strcmp(key, "lamps")) g.s3.lamps = v;
            else if (!strcmp(key, "fx")) g.s3.fx = v;
            else if (!strcmp(key, "weather")) g.s3.weather = v;
            else if (!strcmp(key, "storm")) g.s3.storm = v;   /* 2: lightning all the time, to look at it */
            else if (!strcmp(key, "life")) g.s3.life = v;   /* above 1: more goes on, to look at it */
            else if (!strcmp(key, "torch")) try_torch = v;
            else if (!strcmp(key, "ground")) try_ground = v;
            else if (!strcmp(key, "figures")) figure_light = v;
            else if (!strcmp(key, "whom")) try_whom = (int)v;
            else if (!strcmp(key, "lens")) g.s3.lens = v;
            else if (!strcmp(key, "rooms")) g.s3.rooms = v;   /* 0: all of a map's at once */
            else if (!strcmp(key, "lava")) g.s3.lava = v;
            p += n;
        } else {
            p++;
        }
        while (*p == ',' || *p == ' ')
            p++;
    }
}

/* Programs and the fixed-size resources. Failure only turns the 3D path
   off: the 2D presets don't need it. */
static int s3d_init(void)
{
    s3d_params_init();
    /* The picture's passes get FSR 1 and CAS (third_party/fidelityfx) in
       front of scene3d_pic.frag, for the sharpening. */
    size_t nf = strlen(hd2d_src_ffx_fsr1_cas_glsl), np = strlen(hd2d_src_scene3d_pic_frag);
    char *pic = malloc(nf + np + 1);
    if (!pic)
        return -1;
    memcpy(pic, hd2d_src_ffx_fsr1_cas_glsl, nf);
    memcpy(pic + nf, hd2d_src_scene3d_pic_frag, np + 1);
    static const char def[] = "\n#define LENS_PREP\n";
    char *prep = malloc(nf + np + sizeof def);
    if (!prep) {
        free(pic);
        return -1;
    }
    memcpy(prep, pic, nf + np);
    memcpy(prep + nf + np, def, sizeof def);
    const struct { int prog; const char *vert, *lib, *frag, *name; } ps[] = {
        {P3_SCENE, hd2d_src_scene3d_vert, NULL, hd2d_src_scene3d_frag, "scene3d.frag"},
        {P3_SHADOW, hd2d_src_scene3d_vert, "#define SHADOW_PASS\n", hd2d_src_scene3d_frag,
         "scene3d.frag (shadow)"},
        {P3_UI, NULL, NULL, hd2d_src_ui3d_frag, "ui3d.frag"},
        {P3_COC, NULL, pic, hd2d_src_coc_frag, "coc.frag (3D)"},
        {P3_BRIGHT, NULL, pic, hd2d_src_bright_frag, "bright.frag (3D)"},
        {P3_FINAL, NULL, pic, hd2d_src_final_frag, "final.frag (3D)"},
        {P3_AOPREP, NULL, NULL, hd2d_src_aoprep_frag, "aoprep.frag"},
        {P3_AO, NULL, NULL, hd2d_src_ssao_frag, "ssao.frag"},
        {P3_AOBLUR, NULL, NULL, hd2d_src_aoblur_frag, "aoblur.frag"},
        {P3_RAYS, NULL, NULL, hd2d_src_rays_frag, "rays.frag"},
        {P3_DROPS, hd2d_src_drops_vert, NULL, hd2d_src_drops_frag, "drops.frag"},
        {P3_WEATHER, hd2d_src_weather_vert, NULL, hd2d_src_weather_frag, "weather.frag"},
        {P3_FLASH, NULL, NULL, hd2d_src_flash_frag, "flash.frag"},
        {P3_SKY, NULL, NULL, hd2d_src_sky_frag, "sky.frag"},
        {P3_ADD, NULL, NULL, hd2d_src_add_frag, "add.frag"},
        {P3_BACK, NULL, NULL, hd2d_src_back_frag, "back.frag"},
        {P3_BELOW, NULL, NULL, hd2d_src_below_frag, "below.frag"},
        {P3_LENSPREP, NULL, prep, hd2d_src_lens_frag, "lens.frag (first)"},
        {P3_LENS, NULL, NULL, hd2d_src_lens_frag, "lens.frag"},
        {P3_EASU, NULL, hd2d_src_ffx_fsr1_cas_glsl, hd2d_src_fsr_easu_frag, "fsr_easu.frag"},
        {P3_WSCENE, NULL, "#define WORLD_MAP\n", hd2d_src_scene3d_frag, "scene3d.frag (world)"},
        {P3_WSHADOW, NULL, "#define WORLD_MAP\n#define SHADOW_PASS\n", hd2d_src_scene3d_frag,
         "scene3d.frag (world shadow)"},
        /* port: asset packs' models */
        {P3_MSCENE, NULL, "#define MODEL\n", hd2d_src_scene3d_frag, "scene3d.frag (model)"},
        {P3_MSHADOW, NULL, "#define MODEL\n#define SHADOW_PASS\n", hd2d_src_scene3d_frag,
         "scene3d.frag (model shadow)"},
    };
    /* The world map's vertex shader: scene3d.vert with WORLD_MAP; the
       models' with MODEL. */
    static char wvert[8192], mvert[8192];
    snprintf(wvert, sizeof wvert, "#define WORLD_MAP\n%s", hd2d_src_scene3d_vert);
    snprintf(mvert, sizeof mvert, "#define MODEL\n%s", hd2d_src_scene3d_vert);
    for (size_t k = 0; k < sizeof ps / sizeof *ps; k++) {
        const char *vert = ps[k].prog == P3_WSCENE || ps[k].prog == P3_WSHADOW ? wvert
                           : ps[k].prog == P3_MSCENE || ps[k].prog == P3_MSHADOW ? mvert
                                                                                  : ps[k].vert;
        g.prog[ps[k].prog] = link_vs(vert ? vert : hd2d_src_fullscreen_vert, ps[k].lib,
                                     ps[k].frag, ps[k].name);
        if (!g.prog[ps[k].prog]) {
            free(pic);
            free(prep);
            return -1;
        }
    }
    free(pic);
    free(prep);
    g.s3.t_vram = make_tex(256, 128 + CT_SCENE_MAX_OBJECTS * PART_ROWS, GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT, GL_NEAREST);
    s3d_world_warm();
    g.s3.t_cgram = make_tex(256, 1 + CT_SCENE_MAX_OBJECTS / 16, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    /* The world map's (units 6 and 7, bound for every 3D draw). */
    g.s3.t_world_nrm = make_tex(1, 1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    g.s3.t_forms = make_tex(256, 64, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_LINEAR);
    g.s3.t_cover = make_tex(COVER_W, COVER_H, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    g.s3.t_overlay = make_tex(CT_SCENE_WORLD_STRIDE, 128, GL_R16UI, GL_RED_INTEGER,
                              GL_UNSIGNED_SHORT, GL_NEAREST);
    g.s3.t_back = make_tex(CT_SCENE_STRIDE, CT_SCENE_STRIDE, GL_R16UI, GL_RED_INTEGER,
                           GL_UNSIGNED_SHORT, GL_NEAREST);
    g.s3.t_shore = make_tex(CT_SCENE_WORLD_STRIDE, CT_SCENE_WORLD_STRIDE, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    int rows;
    s3d_plain_map(&rows);
    /* (and the map's flames under them, scene3d_flames.h: 16 a row) */
    g.s3.t_plain = make_tex(16, rows + FLAME_ROWS, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, GL_NEAREST);
    g.s3.t_flow = make_tex(8 * CT_SCENE_STRIDE, 8 * CT_SCENE_STRIDE, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    g.s3.t_edges = make_tex(S3D_EDGE_ROW * 8, S3D_EDGE_ROW * 8 + S3D_CRAFT,   /* (a craft's form under them) */ GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE,
                            GL_NEAREST);
    g.s3.t_box = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE,
                          GL_NEAREST);
    p_glUseProgram(g.prog[P3_WSCENE]);
    p_glUniform1i(U(P3_WSCENE, "uWorldNrm"), 6);
    p_glUniform1i(U(P3_WSCENE, "uOverlayMap"), 7);
    /* port: asset packs: the atlas and its entries (whole pictures, poses,
       in every pass), the models' texture */
    static const int pack_progs[] = {P3_SCENE, P3_SHADOW, P3_WSCENE, P3_WSHADOW, P3_MSCENE,
                                     P3_MSHADOW};
    for (size_t k = 0; k < sizeof pack_progs / sizeof *pack_progs; k++) {
        int P = pack_progs[k];
        p_glUseProgram(g.prog[P]);
        p_glUniform1i(U(P, "uPackRects"), 11);
        p_glUniform1i(U(P, "uPackAtlas"), 12);
        p_glUniform1i(U(P, "uModelTex"), 13);
        p_glUniform1i(U(P, "uVram"), 0);
    }
    p_glUseProgram(0);
    p_glGenVertexArrays(2, g.s3.vao);
    s3d_reserve(&g.s3.map);
    p_glGenBuffers(2, g.s3.vbo);
    p_glGenBuffers(2, g.s3.ebo);
    for (int k = 0; k < 2; k++) {
        p_glBindVertexArray(g.s3.vao[k]);
        p_glBindBuffer(GL_ARRAY_BUFFER, g.s3.vbo[k]);
        p_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.s3.ebo[k]);
        p_glEnableVertexAttribArray(0);
        p_glEnableVertexAttribArray(1);
        p_glEnableVertexAttribArray(2);
        p_glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(s3d_vertex),
                                (const void *)offsetof(s3d_vertex, x));
        p_glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(s3d_vertex),
                                (const void *)offsetof(s3d_vertex, u));
        p_glVertexAttribIPointer(2, 1, GL_UNSIGNED_INT, sizeof(s3d_vertex),
                                 (const void *)offsetof(s3d_vertex, tile));
        p_glEnableVertexAttribArray(5);
        p_glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(s3d_vertex),
                                (const void *)offsetof(s3d_vertex, near));
        p_glEnableVertexAttribArray(6);
        p_glVertexAttribPointer(6, 2, GL_FLOAT, GL_FALSE, sizeof(s3d_vertex),
                                (const void *)offsetof(s3d_vertex, side));
        p_glEnableVertexAttribArray(7);
        p_glVertexAttribPointer(7, 1, GL_FLOAT, GL_FALSE, sizeof(s3d_vertex),
                                (const void *)offsetof(s3d_vertex, cell));
    }
    int lw, lh;
    const uint8_t *beasts = s3d_life_atlas(&lw, &lh);
    g.s3.t_life = make_tex(lw, lh, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    bind_tex(0, g.s3.t_life);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, lw, lh, GL_RGBA, GL_UNSIGNED_BYTE, beasts);
    p_glGenVertexArrays(1, &g.s3.drops_vao);
    p_glGenBuffers(1, &g.s3.drops_vbo);
    p_glBindVertexArray(g.s3.drops_vao);
    p_glBindBuffer(GL_ARRAY_BUFFER, g.s3.drops_vbo);
    for (GLuint k = 0; k < 4; k++)
        p_glEnableVertexAttribArray(k);
    p_glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(s3d_drop), (const void *)offsetof(s3d_drop, r));
    p_glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(s3d_drop), (const void *)offsetof(s3d_drop, x));
    p_glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(s3d_drop), (const void *)offsetof(s3d_drop, u));
    p_glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(s3d_drop), (const void *)offsetof(s3d_drop, amt));
    p_glBindVertexArray(g.vao);
    /* The key light's shadow map: depth, compared on lookup. */
    g.s3.t_shadow = make_tex(S3D_SHADOW_SIZE, S3D_SHADOW_SIZE, GL_DEPTH_COMPONENT24,
                             GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    p_glGenFramebuffers(1, &g.s3.fbo_shadow);
    p_glBindFramebuffer(GL_FRAMEBUFFER, g.s3.fbo_shadow);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, g.s3.t_shadow, 0);
    GLenum none = GL_NONE;
    p_glDrawBuffers(1, &none);
    p_glReadBuffer(GL_NONE);
    int ok = p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!ok || p_glGetError() != GL_NO_ERROR)
        return -1;
    g.s3.ok = 1;
    return 0;
}

static void s3d_free_targets(void)
{
    if (g.s3.fbo)
        p_glDeleteFramebuffers(1, &g.s3.fbo);
    if (g.s3.fbo_lit)
        p_glDeleteFramebuffers(1, &g.s3.fbo_lit);
    g.s3.fbo_lit = 0;
    if (g.s3.fbo_up)
        p_glDeleteFramebuffers(1, &g.s3.fbo_up);
    GLuint t[4] = {g.s3.t_color, g.s3.t_mat, g.s3.t_depth, g.s3.t_up};
    p_glDeleteTextures(4, t);
    g.s3.fbo = g.s3.t_color = g.s3.t_mat = g.s3.t_depth = 0;
    g.s3.fbo_up = g.s3.t_up = 0;
    g.s3.w = g.s3.h = g.s3.up_w = g.s3.up_h = 0;
    for (int k = 0; k < 3; k++)
        target_free(&g.s3.ao[k]);
    target_free(&g.s3.air);
}

static void s3d_shutdown(void)
{
    s3d_free_targets();
    GLuint t[10] = {g.s3.t_plain, g.s3.t_shore, g.s3.t_back, g.s3.t_flow, g.s3.t_vram, g.s3.t_cgram, g.s3.t_shadow, g.s3.t_world_nrm, g.s3.t_overlay,
                   g.s3.t_box};
    p_glDeleteTextures(9, t);
    if (g.s3.fbo_shadow)
        p_glDeleteFramebuffers(1, &g.s3.fbo_shadow);
    p_glDeleteBuffers(2, g.s3.vbo);
    p_glDeleteBuffers(2, g.s3.ebo);
    p_glDeleteVertexArrays(2, g.s3.vao);
    s3d_mesh_free(&g.s3.map);
    s3d_mesh_free(&g.s3.spr);
    memset(&g.s3, 0, sizeof g.s3);
    models_free();   /* port: asset packs' models */
    if (g.m_vao) {
        p_glDeleteBuffers(1, &g.m_vbo);
        p_glDeleteBuffers(1, &g.m_ebo);
        p_glDeleteVertexArrays(1, &g.m_vao);
        g.m_vao = g.m_vbo = g.m_ebo = 0;
    }
    g.model_built = g.model_gen - 1;
}

/* The targets, made the first time the 3D path draws: the render-size
   one with depth (rw x rh), below a render scale of 1 the picture-size
   one EASU fills (pw x ph), and the ambient occlusion's (aw x ah; 0: not
   made). */
static int s3d_resize(int rw, int rh, int pw, int ph, int aw, int ah)
{
    int up = rw != pw || rh != ph;
    if (rw == g.s3.w && rh == g.s3.h && (up ? pw : 0) == g.s3.up_w &&
        (up ? ph : 0) == g.s3.up_h && aw == g.s3.ao[0].w * (aw > 0) &&
        ah == g.s3.ao[0].h * (ah > 0) && (aw > 0) == (g.s3.ao[0].tex != 0))
        return 0;
    s3d_free_targets();
    g.s3.t_color = make_tex(rw, rh, (GLint)g.float_fmt, GL_RGBA, g.float_type, GL_LINEAR);
    g.s3.t_mat = make_tex(rw, rh, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    g.s3.t_depth = make_tex(rw, rh, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT,
                            GL_NEAREST);
    GLuint two[2] = {g.s3.t_color, g.s3.t_mat};
    int ok = !fbo_for(&g.s3.fbo, two, 2) && !fbo_for(&g.s3.fbo_lit, two, 1);
    p_glBindFramebuffer(GL_FRAMEBUFFER, g.s3.fbo);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, g.s3.t_depth, 0);
    ok &= p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (ok && up) {
        g.s3.t_up = make_tex(pw, ph, GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV,
                             GL_LINEAR);
        ok &= !fbo_for(&g.s3.fbo_up, &g.s3.t_up, 1);
    }
    if (ok) {   /* the light in the air */
        g.s3.air.w = (rw + 1) / 2;
        g.s3.air.h = (rh + 1) / 2;
        g.s3.air.tex = make_tex(g.s3.air.w, g.s3.air.h, (GLint)g.float_fmt, GL_RGBA, g.float_type,
                                GL_LINEAR);
        ok &= !fbo_for(&g.s3.air.fbo, &g.s3.air.tex, 1);
    }
    /* The occlusion's: RGBA16F (light, depth), its input RG16F, read as it
       is (nearest), never blended. */
    for (int k = 0; ok && aw > 0 && k < 3; k++) {
        target *t = &g.s3.ao[k];
        t->w = aw;
        t->h = ah;
        t->tex = k == 2 ? make_tex(aw, ah, GL_RG16F, GL_RG, GL_HALF_FLOAT, GL_NEAREST)
                        : make_tex(aw, ah, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, GL_LINEAR);
        ok &= !fbo_for(&t->fbo, &t->tex, 1);
    }
    if (!ok) {
        fprintf(stderr, "hd2d: cannot make the %dx%d 3D targets\n", pw, ph);
        s3d_free_targets();
        return -1;
    }
    g.s3.w = rw;
    g.s3.h = rh;
    g.s3.up_w = up ? pw : 0;
    g.s3.up_h = up ? ph : 0;
    return 0;
}

/* ---- 4x4 matrices, column-major (GL's order) ---- */
static void m4_mul(float *o, const float *a, const float *b)
{
    float r[16];
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < 4; k++)
            r[c * 4 + k] = a[k] * b[c * 4] + a[4 + k] * b[c * 4 + 1] + a[8 + k] * b[c * 4 + 2] +
                           a[12 + k] * b[c * 4 + 3];
    memcpy(o, r, sizeof r);
}

static void v3_norm(float *v)
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int k = 0; k < 3; k++)
        v[k] /= l > 0 ? l : 1;
}

static void m4_look(float *m, const float *eye, const float *at, const float *up)
{
    float f[3] = {at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]};
    v3_norm(f);
    float s[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2],
                  f[0] * up[1] - f[1] * up[0]};
    v3_norm(s);
    float u[3] = {s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};
    float r[16] = {s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0,
                   -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]),
                   -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]),
                   f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2], 1};
    memcpy(m, r, sizeof r);
}

/* flip_y: row 0 of the target is the picture's top, as every intermediate here. */
static void m4_persp(float *m, float fovy, float aspect, float n, float f, int flip_y)
{
    float t = 1.0f / tanf(fovy * 0.5f);
    float r[16] = {t / aspect, 0, 0, 0, 0, flip_y ? -t : t, 0, 0, 0, 0, (f + n) / (n - f), -1,
                   0, 0, 2 * f * n / (n - f), 0};
    memcpy(m, r, sizeof r);
}

static void m4_ortho(float *m, float r_, float t, float n, float f)
{
    float r[16] = {1 / r_, 0, 0, 0, 0, 1 / t, 0, 0, 0, 0, -2 / (f - n), 0,
                   0, 0, -(f + n) / (f - n), 1};
    memcpy(m, r, sizeof r);
}

/* Which of the characters the map is made of are empty: a mesh built while
   they were still loading is built again once they are in. Only the map's
   own (a spell's pictures load beside them), and one that comes and goes, a
   moving tile, soon counts as there for good: each change builds the whole
   map anew. */
static uint32_t s3d_empty_hash(const ct_scene *sc)
{
    static uint8_t used[2][1024], full[2][1024], flips[2][1024], gone[2][1024];
    static uint32_t of, h;
    static int have, map = -1, how;
    int now = sc->layer[0].present << 1 | sc->layer[1].present << 2 | (sc->back_tiles != NULL);
    int fresh = !have || of != sc->map_generation || how != now;
    how = now;
    if (fresh) {
        memset(used, 0, sizeof used);
        for (int l = 0; l < 2; l++)
            for (int y = 0; sc->layer[l].present && y < 2 * sc->map_h && y < CT_SCENE_STRIDE; y++)
                for (int x = 0; x < 2 * sc->map_w && x < CT_SCENE_STRIDE; x++)
                    used[l][sc->layer[l].tiles[y * CT_SCENE_STRIDE + x] & 0x3FF] = 1;
        if (map != (int)sc->map_id)
            memset(flips, 0, sizeof flips);
        have = 1, of = sc->map_generation, map = (int)sc->map_id;
    }
    int changed = fresh;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = &sc->layer[l];
        for (uint32_t t = 0; L->present && t < 1024; t++) {
            if (!used[l][t] && sc->mode == CT_SCENE_FIELD)
                continue;
            uint32_t a = (L->chr_base + t * 16) & 0x7FFF, any = 0;
            for (int k = 0; k < 16 && !any; k++)
                any |= sc->vram[(a + (uint32_t)k) & 0x7FFF];
            uint8_t is = any != 0;
            gone[l][t] = (uint8_t)(is || gone[l][t] == 255 ? (is ? 0 : 255) : gone[l][t] + 1);
            if (fresh)
                full[l][t] = is || flips[l][t] > 3;
            else if (is != full[l][t] && (is || (flips[l][t] <= 3 && gone[l][t] > 20))) {
                full[l][t] = is;
                flips[l][t] += flips[l][t] < 255;
                changed = 1;
            }
        }
    }
    return h += (uint32_t)changed;   /* (a number for this state of them) */
}

/* The overlay plane, in the sprite mesh after the sprites: the world map's
   clouds, or a room's third layer (fog, light, water). */
static int cloud_first, cloud_ni;
static int fog_on, fog_mode, fog_main, fog_held;   /* (held: a text box has its layer) */
static int veil[2] = {1, 1};   /* the third layer is mixed with the front one; with the back one */
static int mix_mode;   /* the back layer on the front one: 0 not, 2 half and half, 3 added, 4 taken away */
/* The bright windows of the map the light comes in through. */
static float beams[S3D_MAX_WINDOWS][5];
static int n_beams;
/* The map's lamps (ct_scene.lamp) where they stand, and this frame's: the
   nearest, with their colors. */
#define MAX_LAMPS 12
static float lamp_at[CT_SCENE_MAX_LAMPS][3];
static uint8_t lamp_ok[CT_SCENE_MAX_LAMPS];
static float lamp_was[CT_SCENE_MAX_LAMPS][7];   /* color, how much, any yet, whose (x, y) */
static float lamp_pos[MAX_LAMPS][3], lamp_col[MAX_LAMPS][3], lamp_etc[MAX_LAMPS][3], lamp_dir[MAX_LAMPS][3];
static int n_lit;
static float lamp_amt;          /* eased: 1 with lamps in view */
static float art_lift = 1.0f;   /* eased: dark art is shown at this power */
#define TOP_SIZE 1024
#define WHO_TALL 128   /* under it, a row of the outlines of who stands about, 64 wide each */
static float who[16][3], who_size[16][3];
static int n_who;
/* What everyone near stands on: their feet (and how wide they are), its hue
   and how dark it is. Eased, so that a step onto a carpet is no switch. */
static float feet[16][4], under[16][4];
static int feet_who[16], n_feet_;
static void find_feet_(const ct_scene *sc, const float *look)
{
    float at[3], size[2], was_at[16][4], was[16][4];
    int first, count, n_was = n_feet_;
    memcpy(was_at, feet, sizeof was_at);
    memcpy(was, under, sizeof was);
    n_feet_ = 0;
    for (int k = 0; n_feet_ < 16 && s3d_stands(&g.s3.spr, k, at, size, &first, &count) >= 0; k++) {
        float c[3], now[4] = {1, 1, 1, 0.35f};
        int who_ = s3d_stands_who(k), had = 0;
        for (int j = 0; who_ && j < n_feet_; j++)
            had |= feet_who[j] == who_;
        if (had || !count || fabsf(at[0] - look[0]) > 300 || fabsf(at[2] - look[2]) > 260)
            continue;
        if (s3d_underfoot(sc, at[0], at[1], at[2], c)) {
            float m = 0.3f * c[0] + 0.55f * c[1] + 0.15f * c[2], seen = powf(fmaxf(m, 0.001f), art_lift);
            for (int j = 0; j < 3; j++)
                now[j] = clampf((c[j] + 0.03f) / (m + 0.03f), 0.55f, 1.6f);
            now[3] = (1 - clampf((seen - 0.08f) / 0.44f, 0, 1)) * (sc->battle ? 0.55f : 1);   /* (fighters stand out) */
        }
        float *to = under[n_feet_], near_ = 20;
        memcpy(to, now, sizeof now);
        for (int j = 0; j < n_was; j++) {
            float d = fabsf(was_at[j][0] - at[0]) + fabsf(was_at[j][2] - at[2]);
            if (d >= near_)
                continue;
            near_ = d;
            for (int i = 0; i < 4; i++)
                to[i] = was[j][i] + 0.12f * (now[i] - was[j][i]);
        }
        feet[n_feet_][0] = at[0], feet[n_feet_][1] = at[1], feet[n_feet_][2] = at[2];
        feet_who[n_feet_] = who_;
        feet[n_feet_++][3] = fminf(size[0], 26);
    }
    for (int k = 0; n_feet_ < 16 && s3d_cast(k, feet[n_feet_]); k++) {
        under[n_feet_][0] = under[n_feet_][1] = under[n_feet_][2] = 1, under[n_feet_][3] = 0;
        feet_who[n_feet_++] = 0;
    }
}
static GLuint t_top, fbo_top;   /* the map from above: how high each px is */

/* The light of each kind of place (CT_MOOD_*): the key light's color, the
   shade's, a tint over all, the haze's. Lit floors keep the art's colors
   but for the tint; the rest shows in shade and on the walls. */
typedef struct {
    float key[3], shade[3], tint[3], haze[3];
    float dim, fire;   /* how much darker than elsewhere, how much stronger its flames */
} mood;
static const mood moods[CT_MOOD_COUNT] = {
    [CT_MOOD_PLAIN] = {{0.55f, 0.51f, 0.44f}, {0.47f, 0.50f, 0.58f}, {1.00f, 1.00f, 1.00f}, {0.27f, 0.30f, 0.37f}},
    [CT_MOOD_DAY] = {{0.68f, 0.60f, 0.44f}, {0.40f, 0.47f, 0.62f}, {1.05f, 1.01f, 0.95f}, {0.42f, 0.50f, 0.60f}},
    [CT_MOOD_NIGHT] = {{0.44f, 0.52f, 0.68f}, {0.38f, 0.45f, 0.64f}, {0.92f, 0.97f, 1.09f}, {0.14f, 0.19f, 0.32f}},
    [CT_MOOD_HOME] = {{0.60f, 0.51f, 0.39f}, {0.47f, 0.47f, 0.53f}, {1.05f, 1.00f, 0.94f}, {0.30f, 0.26f, 0.24f}},
    [CT_MOOD_STONE] = {{0.50f, 0.53f, 0.60f}, {0.41f, 0.46f, 0.60f}, {0.94f, 0.98f, 1.07f}, {0.20f, 0.24f, 0.34f}},
    [CT_MOOD_CAVE] = {{0.48f, 0.52f, 0.58f}, {0.40f, 0.47f, 0.58f}, {0.94f, 0.99f, 1.06f}, {0.13f, 0.18f, 0.24f}},
    [CT_MOOD_MACHINE] = {{0.50f, 0.55f, 0.58f}, {0.42f, 0.49f, 0.58f}, {0.95f, 1.01f, 1.05f}, {0.20f, 0.27f, 0.32f}},
    [CT_MOOD_GLOOM] = {{0.52f, 0.60f, 0.82f}, {0.30f, 0.35f, 0.58f}, {0.88f, 0.96f, 1.16f}, {0.05f, 0.07f, 0.15f}, 0.22f, 1.3f},
    [CT_MOOD_HOT] = {{0.64f, 0.50f, 0.38f}, {0.50f, 0.42f, 0.45f}, {1.07f, 0.98f, 0.92f}, {0.32f, 0.19f, 0.14f}},
};
static mood mood_now;
static float stony(const ct_scene *sc);
static float masonry[4];        /* the stone under this place's edges; 0: none */
static int dim_sky;             /* outdoors at night, by the art */

/* What the console's color math does to a fight's picture (spotlights,
   flashes, spells it draws on its second screen): per pixel, the color
   shown less the one the tile has, 0.5 for none; where a window or a
   sprite is, as beside or above it. */
static GLuint math_tex;
static uint8_t math_out[SCHED_WIDTH * SCHED_HEIGHT * 4];
static int stays_x, stays_y;   /* the map's point at its corner */
static int math_on;
static float flash_add[3], flash_keep[4] = {1, 1, 1, 0};   /* all of the place at once: the light added, what is left of each color, whether */
static float math_foot;   /* a beam from above: the picture row it comes down to (else 0) */
static const uint8_t *math_shown;
static const sched_ppu_state *math_st;
static const sched_prov_px *math_px;
static const sched_vmem *math_mem;
/* A scene may end in white: every color of the palette goes there, until
   nothing is left of the picture. How far it is, and how bright it is then
   (it fades to black from there). No line, shadow or cloud stays behind. */
static void white_out(float out[2])
{
    out[0] = 0, out[1] = 1;
    if (!math_mem || !math_st)
        return;
    int n[32] = {0}, all = 0;
    for (int c = 16; c < 256; c++)
        if (c & 15) {
            uint16_t v = math_mem->cgram[c];
            int r = v & 31, g_ = v >> 5 & 31, b = v >> 10 & 31, least = r < g_ ? r : g_;
            n[least < b ? least : b]++, all++;
        }
    int at = 0;
    for (int sum = 0; at < 31 && (sum += n[at]) * 5 < all; at++)
        ;
    out[0] = clampf(((float)at - 15) / 14, 0, 1);
    out[0] *= out[0];
    out[1] = g.s3.scene ? (float)g.s3.scene->brightness / 15.0f : 1;
}
void hd2d_set_math(const uint8_t *shown, const sched_prov_px *px, const sched_vmem *mem)
{
    math_shown = shown;
    math_px = px;
    math_mem = mem;
}
/* One color the console adds to (or takes from) all of a world map, as for
   its nights: found from the picture, for the map's colors. */
static float wash[3];   /* -1..1 */
static void wash_update(const ct_scene *sc, const sched_ppu_state *st)
{
    wash[0] = wash[1] = wash[2] = 0;
    if (sc->mode != CT_SCENE_WORLD || !st || !math_shown || !math_px || !math_mem || !(st->math_enabled & 2) ||
        (st->add_subscreen && st->sub_enabled) || st->brightness < 1)
        return;
    float lum = (float)st->brightness / 15.0f;
    int n = 0;
    for (int i = 0; i < SCHED_WIDTH * SCHED_HEIGHT; i += 13) {
        const sched_prov_px *q = &math_px[i];
        if (!(q->layer & 8) || !q->flags || (q->flags & SCHED_PROV_OBJ) || (q->layer & 7) > 1)
            continue;
        uint16_t c = math_mem->cgram[q->cidx];
        const uint8_t *b = &math_shown[i * 4];
        n++;
        for (int k = 0; k < 3; k++) {   /* (the most of it: where neither end cut it short) */
            float v = (float)b[2 - k] / 255.0f / lum - (float)(c >> (5 * k) & 31) / 31.0f;
            if (st->subtract_color ? v < wash[k] : v > wash[k])
                wash[k] = v;
        }
    }
    for (int k = 0; k < 3; k++)
        wash[k] = n < 200 || fabsf(wash[k]) < 0.04f ? 0 : wash[k];
}

static void math_show(const ct_scene *sc)
{
    if (!math_tex)
        math_tex = make_tex(SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    bind_tex(9, math_tex);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, math_out);
    stays_x = (int)sc->camera_x, stays_y = (int)sc->camera_y;
    math_on = 1;
}

/* A gate opens in a place's own scene: inside a window's edges the console
   shows nothing of the place, all black or all one color. */
static void gate_update(const ct_scene *sc)
{
    enum { W = SCHED_WIDTH, H = SCHED_HEIGHT };
    for (int black = 1; black >= 0; black--) {
        int n = 0, x0 = W, x1 = -1, y0 = H, y1 = -1;
        float c[3] = {0};
        for (int y = 0; y < H; y += 2)
            for (int x = 0; x < W; x += 2) {
                const sched_prov_px *q = &math_px[y * W + x];
                const uint8_t *b = &math_shown[(y * W + x) * 4];
                if (black ? (q->layer & 7) != 5 || b[0] + b[1] + b[2] > 2
                          : !q->flags || q->flags & SCHED_PROV_OBJ || (q->layer & 7) > 1 || b[2] < 90 || b[0] < 90 || b[1] > 40)
                    continue;
                n++, x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
                for (int k = 0; k < 3; k++)
                    c[k] += (float)b[2 - k] / 255.0f;
            }
        int w = x1 - x0 + 2, h = y1 - y0 + 2;
        if (n < 12 || w > 220 || h > 190 || (black && 4 * n < w * h / 2))
            continue;
        for (int k = 0; k < 3; k++)
            c[k] /= (float)n;
        s3d_spell_gate(0.5f * (float)(x0 + x1 + 2), black ? 0.5f * (float)(y0 + y1 + 2) : (float)y1 + 2, (float)w, (float)h, black, c);
    }
}

static void math_update(const ct_scene *sc)
{
    enum { W = SCHED_WIDTH, H = SCHED_HEIGHT };
    uint8_t *out = math_out;
    math_foot = 0;
    static float d[H][W][4];   /* what is added, and the part of the place's own light that stays */
    math_on = 0;
    one_color = 0;
    for (int k = 0; k < 3; k++)
        flash_add[k] = 0, flash_keep[k] = 1;
    flash_keep[3] = 0;
    static unsigned quiet_at;   /* the last frame that was in no fight */
    if (!sc->battle)
        quiet_at = g.frame;
    if (!math_shown || !math_px || !math_mem)
        return;
    /* (Out of a fight: a light laid over part of the place, one color inside
       a window's edges.) */
    int beam = !sc->battle;
    if (beam && sc->spell && sc->brightness > 3 && g.s3.fx > 0)
        gate_update(sc);
    static float usual[3];
    static int map = -1;
    if (beam && math_st && !(math_st->math_enabled & 3) && sc->brightness > 3 && map != (int)sc->map_id)
        map = (int)sc->map_id, usual[0] = usual[1] = usual[2] = 0;
    int over = beam && math_st && fog_mode == 3 && !fog_main && !fog_held && math_st->sub_enabled == 4;   /* over a light of the third layer */
    if (beam && (sc->mode != CT_SCENE_FIELD || !math_st || (math_st->sub_enabled && !over) || !(math_st->math_enabled & 3) ||
                 sc->brightness < 4 || mix_mode || (fog_mode && !over)))
        return;
    /* how bright the picture is: its pixels without math against their colors */
    double shown = 0, tile = 0;
    int some = 0;
    for (int i = 0; i < W * H; i++) {
        const uint8_t *b = &math_shown[i * 4];
        uint16_t c = math_mem->cgram[math_px[i].cidx];
        if (math_px[i].layer & 8) {
            some++;
        } else if (math_px[i].flags & SCHED_PROV_OBJ) {
            shown += b[0] + b[1] + b[2];
            tile += ((c & 31) + (c >> 5 & 31) + (c >> 10 & 31)) * 255.0 / 31.0;
        }
    }
    /* All the place in one pure color (a spell's red sky): the light and the
       grade, made for a place of many, would have it glare. */
    int pure = 0, place = 0;
    for (int i = 0; i < W * H && !beam; i += 5) {
        uint16_t c = math_mem->cgram[math_px[i].cidx];
        int r = c & 31, v = c >> 5 & 31, b = c >> 10 & 31, hi = r > v ? r > b ? r : b : v > b ? v : b, mid = r + v + b - hi;
        if (!math_px[i].flags || math_px[i].flags & SCHED_PROV_OBJ || (math_px[i].layer & 7) > 1 || hi < 5)
            continue;
        place++, pure += mid * 12 < hi;
    }
    one_color = place > 400 ? clampf(((float)pure / (float)place - 0.5f) / 0.2f, 0, 1) : 0;
    if (some < 64)
        return;
    if (beam) {
        /* (the whole place at once: a flash, a pulse of an alarm. What is always
           there from the start is its mood, and the lights have made that already.) */
        int in = 0, all = 0, every = 0;
        float mean[3] = {0}, own[3] = {0};
        for (int i = 0; i < W * H; i += 3) {
            const sched_prov_px *q = &math_px[i];
            if (!q->flags || q->flags & SCHED_PROV_OBJ || (q->layer & 7) > 1)
                continue;
            every++;
            if (!(math_st->math_enabled >> (q->layer & 7) & 1))
                continue;
            all++;
            if (!(q->layer & 8))
                continue;
            in++;
            uint16_t c = math_mem->cgram[q->cidx];
            for (int k = 0; k < 3; k++) {
                float t = (float)(c >> (5 * k) & 31) / 31.0f;
                mean[k] += (float)math_shown[i * 4 + 2 - k] / 17.0f / (float)sc->brightness - t;
                own[k] += t;
            }
        }
        if (in * 50 < all)
            return;
        /* (Beside a light of the third layer, everywhere that one isn't: what
           most of the place has added to it.) */
        int beside = over && in * 10 > all * 6;
        if (beside) {
            static uint16_t n[3][64];
            if (math_st->half_color || math_st->subtract_color)
                return;
            memset(n, 0, sizeof n);
            for (int i = 0; i < W * H; i += 3) {
                const sched_prov_px *q = &math_px[i];
                if (!q->flags || q->flags & SCHED_PROV_OBJ || (q->layer & 7) > 1 || !(q->layer & 8))
                    continue;
                uint16_t c = math_mem->cgram[q->cidx];
                for (int k = 0; k < 3; k++) {
                    float d = ((float)math_shown[i * 4 + 2 - k] / 17.0f / (float)sc->brightness - (float)(c >> (5 * k) & 31) / 31.0f) * 31.0f;
                    n[k][(int)clampf(d + 0.5f, 0, 63)]++;
                }
            }
            for (int k = 0; k < 3; k++) {
                int at = 0;
                for (int sum = 0; at < 31 && (sum += n[k][at]) * 2 < in; at++)
                    ;
                mean[k] = (float)at / 31.0f * (float)in;
            }
        }
        if (beside || in * 20 > all * 19 || math_st->subtract_color) {
            if ((over && !beside) || (!beside && in * 20 <= all * 19))
                return;
            if (in * 20 < every * 17)   /* (one layer's own: the clouds under a ship) */
                return;
            float most = 0;
            for (int k = 0; k < 3; k++) {
                mean[k] /= (float)in;
                usual[k] = map != (int)sc->map_id ? mean[k] : usual[k];
                mean[k] -= usual[k];
                most = fmaxf(most, fabsf(mean[k]));
            }
            map = (int)sc->map_id;
            if (most < 0.01f)
                return;
            for (int k = 0; k < 3; k++) {
                flash_add[k] = fmaxf(mean[k], 0);
                flash_keep[k] = clampf(1 + mean[k] * (float)in / fmaxf(own[k], 1), 0.15f, 1);
            }
            flash_keep[3] = 1;
            for (int i = 0; i < W * H; i++) {
                for (int k = 0; k < 3; k++)
                    out[i * 4 + k] = (uint8_t)(clampf(mean[k], -1, 1) * 127.0f + 128.0f);
                out[i * 4 + 3] = 255;
            }
            math_show(sc);
            return;
        }
    }
    float lum = tile > 4000 ? (float)(shown / tile) : 1.0f;
    lum = lum > 0.93f ? 1.0f : lum < 0.05f ? 0.05f : lum;
    /* Where it darkens: how much of its light a spot keeps, over 8 x 8 px and
       those around (pixel by pixel the art's own steps would grow harsh). */
    static float kept[H / 8][W / 8][2], left[H / 8][W / 8];
    memset(kept, 0, sizeof kept);
    /* Where a color is as bright as can be, more was added than is seen: as
       much as to the darker ones near it. */
    static float most[H / 16][W / 16][3];
    static uint8_t full[H][W];
    memset(most, 0, sizeof most);
    memset(full, 0, sizeof full);
    int16_t under_[H];
    int holes = 0;
    memset(under_, -1, sizeof under_);
    int last = -1;
    for (int y = 0; y < H; y++) {
        int prev = -1;
        uint8_t hole[W] = {0};   /* nothing of the map is on the screen: a run of it, not a chink between leaves */
        for (int x = 0, from = -1; sc->battle && x <= W; x++) {
            const sched_prov_px *q = &math_px[y * W + x];
            if (x < W && (q->flags & SCHED_PROV_OBJ || (q->layer & 7) == 5)) {
                /* (who is drawn under the map shows only in it too) */
                from = from < 0 && (!(q->flags & SCHED_PROV_OBJ) || (sc->oam[2 * (q->index & 127) + 1] >> 12 & 3) < 2) ? x : from;
                continue;
            }
            if (from >= 0 && x - from >= 14)
                holes += x - from, memset(hole + from, 1, (size_t)(x - from));
            from = -1;
        }
        for (int x = 0; x < W; x++) {
            const sched_prov_px *q = &math_px[y * W + x];
            int ly = q->layer & 7;
            if (sheet_on && ly == 2 && !(q->flags & SCHED_PROV_OBJ) && boxes && boxes[y * W + x] == 2) {
                /* (as the console mixes: added to the place, half and half with it,
                   the place taken from it; or nothing of the place shows) */
                uint16_t c = math_mem->cgram[q->cidx];
                int mix = q->layer & 8 && math_st && math_st->add_subscreen && math_st->sub_enabled;
                float half = mix && math_st->half_color ? 0.5f : 1.0f;
                for (int k = 0; k < 3; k++)
                    d[y][x][k] = mix ? half * (float)(c >> (5 * k) & 31) / 31.0f : (float)math_shown[(y * W + x) * 4 + 2 - k] / 255.0f / lum;
                d[y][x][3] = !mix ? 0 : math_st->subtract_color ? -half : half;
                for (int i = prev + 1; i < x; i++)
                    memcpy(d[y][i], d[y][prev < 0 ? x : prev], sizeof d[y][i]);
                prev = x;
                continue;
            }
            if (hole[x] && (ly == 5 || (q->flags & SCHED_PROV_OBJ && (sc->oam[2 * (q->index & 127) + 1] >> 12 & 3) < 2))) {   /* a hole: the map isn't shown there */
                for (int k = 0; k < 3; k++)
                    d[y][x][k] = q->flags & SCHED_PROV_OBJ ? 0 : (float)math_shown[(y * W + x) * 4 + 2 - k] / 255.0f / lum;
                d[y][x][3] = 0;
                for (int i = prev + 1; i < x; i++)
                    memcpy(d[y][i], d[y][prev < 0 ? x : prev], sizeof d[y][i]);
                prev = x;
                continue;
            }
            if (!q->flags || (q->flags & SCHED_PROV_OBJ) || ly > 1 || (q->chr >= 0x1F00 && q->chr < 0x2000) ||
                (q->chr >= 0x4FC0 && q->chr < 0x5000))
                continue;   /* a sprite, a window */
            if (!ly && (mix_mode || fog_mode) && s3d_is_water(sc->camera_x + x, sc->camera_y + y))
                continue;   /* water the console always mixes: the 3D view does that itself */
            uint16_t c = math_mem->cgram[q->cidx];
            const uint8_t *b = &math_shown[(y * W + x) * 4];
            for (int k = 0; k < 3; k++) {
                float v = q->layer & 8 ? (float)b[2 - k] / 255.0f / lum - (float)(c >> (5 * k) & 31) / 31.0f : 0.0f;
                d[y][x][k] = v;
                float t = (float)(c >> (5 * k) & 31) / 31.0f;
                kept[y / 8][x / 8][0] += t + v;
                kept[y / 8][x / 8][1] += t;
            }
            if (q->layer & 8)
                for (int k = 0; k < 3; k++) {
                    float *m = &most[y / 16][x / 16][k];
                    *m = d[y][x][k] > *m ? d[y][x][k] : *m;
                    full[y][x] |= (uint8_t)((float)b[2 - k] > 247.0f * lum) << k;
                }
            d[y][x][3] = 1;
            for (int i = prev + 1; i < x; i++)
                for (int k = 0; k < 4; k++)
                    d[y][i][k] = prev < 0 ? d[y][x][k]
                                          : d[y][prev][k] + (d[y][x][k] - d[y][prev][k]) * (float)(i - prev) / (float)(x - prev);
            prev = x;
        }
        if (prev < 0) {
            if (last >= 0)
                under_[y] = (int16_t)last;   /* below */
            else
                for (int x = 0; x < W; x++)
                    d[y][x][0] = d[y][x][1] = d[y][x][2] = 0, d[y][x][3] = 1;
            continue;
        }
        for (int i = prev + 1; i < W; i++)
            memcpy(d[y][i], d[y][prev], sizeof d[y][i]);
        last = y;
    }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int k = 0; k < 3 && full[y][x]; k++)
                for (int j = 0; full[y][x] >> k & 1 && j < 9; j++) {
                    int u = x / 16 + j % 3 - 1, v = y / 16 + j / 3 - 1;
                    if (u >= 0 && v >= 0 && u < W / 16 && v < H / 16 && most[v][u][k] > d[y][x][k])
                        d[y][x][k] = most[v][u][k];
                }
    for (int y = 0, last = 0; y < H; y++) {   /* under the windows: as above them, but for a shape cut out of it */
        if ((last = under_[y]) < 0)
            continue;
        int whole = 0;
        while (whole < W - 1 && d[last][whole][3] != 1)
            whole++;
        for (int x = 0; x < W; x++)
            memcpy(d[y][x], d[last][y - last < 10 || d[last][x][3] == 1 || d[last][whole][3] != 1 ? x : whole], sizeof d[y][x]);
    }
    /* A narrow light that comes in at the top and ends on the ground stands
       upright there; one on the floor would lean and break over what is high. */
    int top = 0, foot = 0, wide = 0, first = 0, over_ = 0;
    while (top < H - 1 && under_[top] < 0 && d[top][0][3] == 1 && !memcmp(d[top][0], d[top][W - 1], sizeof d[0][0]) &&
           !memcmp(d[top][0], d[top][W / 2], sizeof d[0][0]))
        top++;
    for (int y = 0; y < H; y++) {
        int n = 0;
        for (int x = 0; x < W; x++)
            n += fmaxf(d[y][x][0], fmaxf(d[y][x][1], d[y][x][2])) > 0.3f;
        wide = n > wide ? n : wide;
        foot = n ? y : foot;
        over_ = over_ ? over_ : n;
        if (n && !math_foot)
            first = y, math_foot = y < 48 && (y <= top + 2 || under_[y - 1] >= 0) ? 1 : -1;   /* (where it begins) */
    }
    /* (in a place's own scene: only one that gets narrower all the way down) */
    if (beam && (over_ + 4 < wide || over_ < 40 || first > 2))
        math_foot = 0;
    math_foot = math_foot > 0 && wide < 112 && foot > 60 && foot < 200 ? (float)foot : 0;
    for (int y = 0; y < first && math_foot > 0; y++)   /* (and on up, behind a line of text) */
        memcpy(d[y], d[first + 1], sizeof d[y]);
    for (int y = 0; y < H / 8; y++)
        for (int x = 0; x < W / 8; x++) {
            float a = 0, b = 0;
            for (int j = -1; j <= 1; j++)
                for (int i = -1; i <= 1; i++)
                    if (y + j >= 0 && y + j < H / 8 && x + i >= 0 && x + i < W / 8)
                        a += kept[y + j][x + i][0], b += kept[y + j][x + i][1];
            left[y][x] = b > 1.0f ? clampf(a / b, 0, 1) : 1.0f;
        }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t *o = &out[(y * W + x) * 4];
            float stays = 1;
            for (int k = 0; k < 4; k++) {
                float v = 0, n = 0;
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++)
                        if (y + j >= 0 && y + j < H && x + i >= 0 && x + i < W) {
                            v += d[y + j][x + i][k];
                            n++;
                        }
                if (k == 3) {
                    stays = v / n;
                    break;
                }
                v = (d[y][x][3] == 0 ? fmaxf(d[y][x][k], v / n) : v / n) * 127.0f + 128.0f;   /* (stars stay sharp) */
                o[k] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
            }
            float bx = clampf(((float)x - 3.5f) / 8, 0, W / 8 - 1), by = clampf(((float)y - 3.5f) / 8, 0, H / 8 - 1);
            int i = (int)bx, j = (int)by, i1 = i + 1 < W / 8 ? i + 1 : i, j1 = j + 1 < H / 8 ? j + 1 : j;
            bx -= (float)i, by -= (float)j;
            o[3] = (uint8_t)(128.5f + 127 * stays * ((left[j][i] * (1 - bx) + left[j][i1] * bx) * (1 - by) +
                                    (left[j1][i] * (1 - bx) + left[j1][i1] * bx) * by));
        }
    /* A bright haze that only stays over a place in the open, as the fight
       goes on, would wash it out (the sun has lit it already): little of it.
       What comes and goes or moves is a spell's. */
    static float was[H / 16][W / 16], haze;
    static int calm, own;   /* own: it was there when the fight began */
    static unsigned before;
    float sum = 0, off = 0;
    for (int y = 0; y < H / 16; y++)
        for (int x = 0; x < W / 16; x++) {
            const float *q = d[y * 16 + 8][x * 16 + 8];
            float v = (q[0] + q[1] + q[2]) / 3;
            sum += v, off += fabsf(v - was[y][x]);
            was[y][x] = v;
        }
    sum /= (float)(H / 16 * (W / 16)), off /= (float)(H / 16 * (W / 16));
    int anew = g.frame - before > 30;
    before = g.frame;
    if (anew || !sc->battle)
        own = g.frame - quiet_at < 60;
    calm = anew ? 60 : off < 0.02f ? calm + 1 : calm > 60 ? 40 : 0;
    float want = sc->battle && own && sc->sky && calm >= 30 && sum > 0.08f ? 0.25f : 1.0f;
    haze = anew ? want : haze + clampf(want - haze, -0.04f, 0.1f);
    /* (beside lightning that gives a light of its own, the console's flat
       one is but a flicker) */
    static float own_light = 1;
    own_light = anew ? 1 : own_light + clampf((bolt_pic ? 0.30f : 1.0f) - own_light, -0.35f, 0.05f);
    float keep_ = haze * own_light;
    for (int i = 0; i < W * H && keep_ < 0.99f; i++) {
        for (int k = 0; k < 3; k++)
            out[i * 4 + k] = (uint8_t)(128.5f + keep_ * (float)(out[i * 4 + k] - 128));
        if (own_light < 0.99f && out[i * 4 + 3] >= 128)
            out[i * 4 + 3] = (uint8_t)(255.5f + own_light * (float)(out[i * 4 + 3] - 255));
    }
    if (sc->battle && g.s3.fx > 0 && sc->mode == CT_SCENE_FIELD && s3d_spell_shapes(sc, out))
        holes = 0;      /* (those are made in the round) */
    math_show(sc);
    s3d_hole = holes > 300;
}

/* A map's rooms (s3d_rooms): those the game has in its own picture show,
   the others, that only a wider one would, are left out; eased. */
static uint8_t room_of[S3D_ROOM_TILES * S3D_ROOM_TILES];
static int n_rooms;
static float room_open[256];
static GLuint room_tex, seam_tex;
static int n_seams;
static int place_ends;   /* (its last row, where something else lies further down its map; 0: nothing) */
static float room_at(float x, float y)
{
    if (place_ends > 0 && y > (float)place_ends + 4)
        return 0;
    int u = (int)x >> 3, v = (int)y >> 3;
    if (!n_rooms || u < 0 || v < 0 || u >= S3D_ROOM_TILES || v >= S3D_ROOM_TILES)
        return 1.0f;
    return room_open[room_of[v * S3D_ROOM_TILES + u]];
}
/* A spell may fade the place's own colors, to black, blue or white: what is
   left of each (1: all), and how far it has gone to white (0). */
static void place_fade(const ct_scene *sc, float left[3], float white[3])
{
    static float was[3];
    float now[3] = {0};
    for (int c = 16; c < 128 && sc->cgram; c++)
        for (int i = 0; i < 3; i++)
            now[i] += (float)(sc->cgram[c] >> (5 * i) & 31) / (31.0f * 112);
    for (int i = 0; i < 3; i++) {
        left[i] = 1, white[i] = 0;
        if (!sc->battle)
            was[i] = now[i];
        else if (was[i] > 0.02f && now[i] < 0.88f * was[i])
            left[i] = now[i] / (0.88f * was[i]);
        else if (was[i] > 0.02f && now[i] > was[i] + 0.06f)
            white[i] = (sc->spell & CT_SPELL_DARK ? 0 : sc->spell_by != 0xFF ? 0.25f : 1.0f) * clampf((now[i] - was[i] - 0.06f) / (0.94f - was[i]), 0, 1);
    }
}
/* The same, and not where a spell has swallowed the place. */
static float lit_at(float x, float y)
{
    int u = (int)x - stays_x, v = (int)y - stays_y;
    float s = u >= 0 && v >= 0 && u < SCHED_WIDTH && v < SCHED_HEIGHT ? fabsf((float)math_out[(v * SCHED_WIDTH + u) * 4 + 3] - 128.0f) / 127.0f : 1.0f;
    return room_at(x, y) * (s < 0.3f ? s / 0.3f : 1.0f);
}
static void rooms_update(const ct_scene *sc, int fresh)
{
    enum { N = S3D_ROOM_TILES };
    static uint8_t px[N * N];
    if (fresh) {
        static uint32_t map;
        int was = n_rooms;
        n_rooms = sc->mode == CT_SCENE_FIELD && sc->front != 2 && g.s3.rooms > 0 && !(g.s3.look[0] != 0 || g.s3.look[1] != 0)
                      ? s3d_rooms(sc, room_of) : 0;
        fresh = map != sc->map_id || was != n_rooms;   /* (a door opening is no new place) */
        map = sc->map_id;
    }
    if (!n_rooms)
        return;
    int seen[256] = {0}, any = 0;
    /* (Not what only its edge cuts; but a place no wider than the picture has
       nothing beside it: there its edges are its own walls and pillars.) */
    int edge = sc->map_w <= 16 ? 0 : 5, tall = sc->halves[0] > 0;   /* (above and below other rooms may be, but in a hall) */
    for (int y = tall ? -2 : 5; y < (tall ? 31 : 23); y++)
        for (int x = edge; x < 32 - edge; x++) {
            int u = x + (int)(sc->camera_x >> 3), v = y + (int)(sc->camera_y >> 3);
            int k = u >= 0 && v >= 0 && u < N && v < N ? room_of[v * N + u] : 0;
            seen[k]++;
            any |= k > 0 && seen[k] >= 6;
        }
    for (int k = 1; k <= n_rooms; k++) {
        float to = !any ? room_open[k] : seen[k] >= 6 ? 1.0f : 0.0f;
        room_open[k] = fresh ? to : room_open[k] + (to - room_open[k] > 0.09f ? 0.09f : to - room_open[k] < -0.06f ? -0.06f : to - room_open[k]);
    }
    room_open[0] = 1.0f;
    room_open[S3D_ROOM_NEVER] = 0.0f;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++)
            px[y * N + x] = (uint8_t)(room_open[room_of[y * N + x]] * 255.0f);
    if (!room_tex)
        room_tex = make_tex(N, N, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_NEAREST);
    bind_tex(4, room_tex);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, N, N, GL_RED, GL_UNSIGNED_BYTE, px);
}

/* The seams in a landscape's art (s3d_seams): once as its colors are there,
   and again should they turn out brighter (it fades in). */
static void seams_update(const ct_scene *sc, int fresh)
{
    enum { N = S3D_ROOM_TILES };
    static uint8_t px[N * N * 4];
    static int had, wait;
    if (fresh)
        had = wait = n_seams = 0;
    if (sc->mode != CT_SCENE_FIELD || g.s3.seams <= 0 || (wait && --wait))
        return;
    int sum = 0;
    for (int k = 16; k < 128; k++)
        sum += (sc->cgram[k] & 31) + (sc->cgram[k] >> 5 & 31) + (sc->cgram[k] >> 10 & 31);
    wait = 15;
    if (sum <= had + had / 8 + 200)
        return;
    had = sum;
    n_seams = s3d_seams(sc, px);
    if (!seam_tex)
        seam_tex = make_tex(N, N, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    bind_tex(6, seam_tex);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, N, N, GL_RGBA, GL_UNSIGNED_BYTE, px);
}

static void place_lamps(const ct_scene *sc)
{
    static float old[CT_SCENE_MAX_LAMPS][7];
    static uint32_t on_map;
    memcpy(old, lamp_was, sizeof old);
    memset(lamp_was, 0, sizeof lamp_was);
    for (int k = 0; k < sc->n_lamps && k < CT_SCENE_MAX_LAMPS; k++) {   /* the map built again: each as it was */
        for (int j = 0; j < CT_SCENE_MAX_LAMPS && sc->map_id == on_map && !lamp_was[k][4]; j++)
            if (old[j][4] > 0 && fabsf(old[j][5] - (float)sc->lamp[k].x) < 13 && fabsf(old[j][6] - (float)sc->lamp[k].y) < 13)
                memcpy(lamp_was[k], old[j], sizeof lamp_was[k]);
        lamp_was[k][5] = (float)sc->lamp[k].x;
        lamp_was[k][6] = (float)sc->lamp[k].y;
    }
    on_map = sc->map_id;
    for (int k = 0; k < sc->n_lamps && k < CT_SCENE_MAX_LAMPS; k++) {
        lamp_ok[k] = (uint8_t)s3d_find_point(&g.s3.map, (float)sc->lamp[k].x + 0.5f,
                                             (float)sc->lamp[k].y + 0.5f, lamp_at[k]);
        if (sc->vista) {
            s3d_vista_point(sc, (float)sc->lamp[k].x, (float)sc->lamp[k].y, lamp_at[k]);
            lamp_ok[k] = 1;
        }
        lamp_at[k][1] = fmaxf(lamp_at[k][1] + 2.0f, 15.0f);
        lamp_at[k][2] += 6.0f;   /* off the wall it hangs on */
    }
}

/* Among the nearest MAX_LAMPS: a light at pos, q its distance squared. */
static float spell_lit;    /* how strong a fight's spells shine just now */
static float lamp_aim[3];  /* of the next one: the way it shines (0: all ways) */
static float lamp_paint;   /* of the next one: 1 if it colors what it falls on */
static void add_lamp(float *d, float q, const float *pos, const float *c, float on, float reach, float flame)
{
    if (n_lit == MAX_LAMPS && q >= d[MAX_LAMPS - 1])
        return;
    int j = n_lit < MAX_LAMPS ? n_lit++ : MAX_LAMPS - 1;
    for (; j > 0 && d[j - 1] > q; j--) {
        d[j] = d[j - 1];
        memcpy(lamp_pos[j], lamp_pos[j - 1], sizeof lamp_pos[j]);
        memcpy(lamp_col[j], lamp_col[j - 1], sizeof lamp_col[j]);
        memcpy(lamp_etc[j], lamp_etc[j - 1], sizeof lamp_etc[j]);
        memcpy(lamp_dir[j], lamp_dir[j - 1], sizeof lamp_dir[j]);
    }
    d[j] = q;
    memcpy(lamp_pos[j], pos, sizeof lamp_pos[j]);
    for (int i = 0; i < 3; i++)
        lamp_col[j][i] = c[i] * on;
    lamp_etc[j][0] = reach;
    lamp_etc[j][1] = flame;
    lamp_etc[j][2] = lamp_paint;
    memcpy(lamp_dir[j], lamp_aim, sizeof lamp_dir[j]);
}
static int torch_age, crystals;
static const uint8_t *below_px;   /* on its way to the GPU, some rows a frame */
static int below_rows;
static int n_shafts;   /* (hd2d_sunlight.h) */
static int no_water;
static float sink_at[S3D_MAX_SINKS][3], sand_ink[3];
static int n_sink;
static float wear_at[24][5];
static int n_wear;
static s3d_panel panel[S3D_PANELS];
static float panel_on[S3D_PANELS];
static int n_panels, panel_age;
static void find_torches(const ct_scene *sc)   /* (a place may fade in: its colors come late) */
{
    if (!sc->battle && panel_age < 121 && panel_age++ % 30 == 0)
        n_panels = s3d_find_panels(sc, &g.s3.map, panel, S3D_PANELS);
    crystals = sc->mood == CT_MOOD_CAVE && sc->rocky && !sc->lava && !sc->sand;
    if ((stony(sc) < 1 && !crystals) || sc->front || sc->vista || sc->battle) {
        if (!sc->battle)
            s3d_no_torches();
        return;
    }
    if (torch_age < 121 && torch_age++ % 30 == 0) {
        if (crystals)
            s3d_find_crystals(sc);
        else
            s3d_find_torches(sc);
        n_wear = s3d_wear(sc, sc->mood == CT_MOOD_HOT, wear_at, 24);
    }
}
/* Where a fan of light from over a hall lies on the floor just now: its
   middle, half its length, whether along z, how bright (hd2d_sunlight.h). */
static float scan_line[6], alarm_;   /* (and the alarm it gives: 0-1, how red all the place is) */
static void light_lamps(const ct_scene *sc, const float *at)
{
    find_torches(sc);
    enum { SIDE = 8 * CT_SCENE_STRIDE, ROWS = SIDE / 16 };
    for (int k = sc->brightness < 12 ? 4 : 1; below_px && below_rows < SIDE && k > 0; k--) {
        bind_tex(0, g.s3.t_flow);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, below_rows, SIDE, ROWS, GL_RGBA, GL_UNSIGNED_BYTE, below_px + 4 * SIDE * below_rows);
        below_rows += ROWS;
    }
    /* Shown once this map's own rows are there, at once while the screen is
       dark: a room that fades in has its outer walls from the start. */
    if (below_px && (below_rows >= SIDE || below_rows >= 16 * sc->map_h + 160))
        masonry[3] = sc->brightness < 12 ? 1.0f : fminf(masonry[3] + (1 - masonry[3]) * 0.15f + 0.001f, 1.0f);
    float d[MAX_LAMPS];
    int fixed = 0;   /* (a burst's flash must not dim the room) */
    n_lit = 0;
    if (sc->mode == CT_SCENE_FIELD && g.s3.lamps > 0) {
        for (int k = 0; k < sc->n_lamps && k < CT_SCENE_MAX_LAMPS; k++) {
            float dx = lamp_at[k][0] - at[0], dz = lamp_at[k][2] - at[2], q = dx * dx + dz * dz, c[3];
            if (!lamp_ok[k] || q > 420.0f * 420.0f || (n_lit == MAX_LAMPS && q >= d[MAX_LAMPS - 1]))
                continue;
            float on = s3d_glow_at(sc, sc->lamp[k].layer, sc->lamp[k].x, sc->lamp[k].y, c);
            on = (on - 0.5f) / 0.35f;
            on = on < 0 ? 0 : on > 1 ? 1 : on;
            /* eased: the art changes in steps, a few times a second */
            float *was = lamp_was[k], e = was[4] > 0 ? on < 0.05f ? 0.15f : 0.03f : 1.0f;
            was[4] = 1;
            for (int i = 0; i < 3; i++)
                c[i] = was[i] += (c[i] - was[i]) * e;
            on = was[3] += (on - was[3]) * e;
            on *= room_at((float)sc->lamp[k].x, (float)sc->lamp[k].y);
            if (on <= 0)
                continue;
            on = (on > 1 ? 1 : on) * g.s3.lamps * (sc->sky ? 0.7f : 1.0f);
            float t = (float)(g.frame % 360000u) / 60.0f, h = (float)k * 1.7f;
            if (sc->lamp[k].flicker)   /* slow breathing and a little quick shiver */
                on *= 0.93f + 0.05f * sinf(t * 5.1f + h) + 0.035f * sinf(t * 12.7f + 2.3f * h) * sinf(t * 3.1f + h);
            /* embers only off fires that are red: not a green flame, not a lamp's glass */
            int red = sc->lamp[k].flicker && c[0] > 1.25f * c[1];
            if (mood_now.fire > 0 && c[0] >= c[2]) {   /* warm against the cold of the place */
                c[1] = fminf(c[1], 0.62f);
                c[2] = fminf(c[2], 0.24f);
            }
            float from[3] = {lamp_at[k][0], lamp_at[k][1], lamp_at[k][2]};
            if (sc->lamp[k].flicker) {   /* a flame leans this way and that: the shadows with it */
                from[0] += 1.1f * sinf(t * 2.9f + h) + 0.6f * sinf(t * 7.3f + 1.9f * h);
                from[1] += 0.9f * sinf(t * 4.3f + 2.1f * h);
                from[2] += 0.7f * sinf(t * 3.7f + 0.7f * h);
            }
            on *= sc->lamp[k].half ? 0.5f : 1.0f;   /* (the ground is painted in its light) */
            add_lamp(d, q, from, c, on * (1.0f + mood_now.fire), (float)sc->lamp[k].reach,
                     red ? 1.0f : 0.0f);
        }
        if (try_torch >= 0 && try_whom < sc->n_objects) {   /* to try the shadows */
            const ct_scene_object *o = &sc->object[try_whom];
            float g_ = s3d_ground(sc, try_whom), way = try_torch * 0.0174533f;
            const float by[3] = {(float)o->x + 34 * sinf(way), g_ + 26, (float)o->y + g_ + 34 * cosf(way)}, warm[3] = {1.0f, 0.62f, 0.24f};
            add_lamp(d, 0, by, warm, 1.0f, 130, 0);
        }
        for (int k = 0; k < n_sink && sc->sand; k++) {   /* light comes up from under the sand that sinks */
            const float *q = sink_at[k], ember[3] = {1.0f, 0.66f, 0.26f};
            float t = (float)(g.frame % 360000u) / 60.0f, gl = s3d_floor_at(sc, q[0], q[1]), by[3] = {q[0], gl + 7, q[1] + gl}, dx = by[0] - at[0], dz = by[2] - at[2];
            add_lamp(d, 0.5f * (dx * dx + dz * dz), by, ember, 0.30f * g.s3.lamps * (0.82f + 0.13f * sinf(0.7f * t + 2.0f * (float)k) + 0.05f * sinf(3.9f * t)) * room_at(q[0], q[1]), 1.9f * q[2] + 30, 0);
        }
        float fire_[3];
        for (int k = 0; s3d_torch(k, fire_); k++) {
            float dx = fire_[0] - at[0], dz = fire_[2] - at[2], t = (float)(g.frame % 360000u) / 60.0f, h = 1.9f * (float)k;
            if (crystals) {   /* they glow, slowly more and less */
                static const float ink[3][3] = {{0.25f, 0.85f, 1.0f}, {0.72f, 0.42f, 1.0f}, {0.35f, 1.0f, 0.62f}};
                float by[3] = {fire_[0], fire_[1] + 9, fire_[2] + 6};
                if (dx * dx + dz * dz < 420.0f * 420.0f)
                    add_lamp(d, dx * dx + dz * dz, by, ink[sc->map_id % 3], g.s3.lamps * (0.72f + 0.14f * sinf(t * 0.9f + h)) * room_at(fire_[0], fire_[2] - fire_[1]), 92, 0);
                continue;
            }
            const float warm[3] = {1.0f, 0.60f, 0.24f};
            float by[3] = {fire_[0] + 1.1f * sinf(t * 2.9f + h) + 0.6f * sinf(t * 7.3f + 1.9f * h), fire_[1] + 6, fire_[2] + 7};
            if (dx * dx + dz * dz < 420.0f * 420.0f)
                add_lamp(d, dx * dx + dz * dz, by, warm, 0.95f * g.s3.lamps * (0.93f + 0.05f * sinf(t * 5.1f + h) + 0.035f * sinf(t * 12.7f + 2.3f * h)) * room_at(fire_[0], fire_[2] - fire_[1]), 125, 1.0f);
        }
        for (int k = 0; k < n_panels; k++) {         /* and the little ones on its machines */
            const s3d_panel *q = &panel[k];
            float dx = q->at[0] - at[0], dz = q->at[2] - at[2], far_ = dx * dx + dz * dz;
            if (far_ > 300.0f * 300.0f)
                continue;
            if ((g.frame + (unsigned)k) % 4 == 0)
                panel_on[k] += (s3d_panel_on(sc, q) - panel_on[k]) * 0.5f;
            if (panel_on[k] > 0.05f)   /* (the place's own lamps before them) */
                add_lamp(d, 2.5f * far_ + 900, q->at, q->c, 1.5f * q->amt * panel_on[k] * g.s3.lamps * (float)sc->panels / 255 * room_at((float)q->x, (float)q->y), 52 + 40 * q->amt, 0);
        }
        for (int k = 0; k < sc->n_lights; k++) {     /* those put there by hand */
            const ct_scene_light *q = &sc->light[k];
            float t = (float)(g.frame % 360000u) / 60.0f, h = (float)k * 1.7f, on = 0.01f * (float)q->amt;
            float gl = s3d_floor_at(sc, (float)q->x, (float)q->y);
            float by[3] = {(float)q->x, gl + (float)q->h, (float)q->y + gl}, rgb[3] = {(float)q->r / 255.0f, (float)q->g / 255.0f, (float)q->b / 255.0f};
            if (q->way == CT_LIGHT_FLAME || q->way == CT_LIGHT_BARREL || q->way == CT_LIGHT_SCONCE) {
                on *= 0.93f + 0.05f * sinf(t * 5.1f + h) + 0.035f * sinf(t * 12.7f + 2.3f * h) * sinf(t * 3.1f + h);
                by[0] += 1.1f * sinf(t * 2.9f + h) + 0.6f * sinf(t * 7.3f + 1.9f * h);
            } else if (q->way == CT_LIGHT_PULSE) {
                on *= 0.72f + 0.28f * sinf(t * 1.6f + h);
            } else if (q->way == CT_LIGHT_ALARM) {
                on *= 0.35f + 0.65f * powf(0.5f + 0.5f * sinf(t * 3.4f + h), 2);
                by[0] += 14 * cosf(t * 3.4f + h), by[2] += 14 * sinf(t * 3.4f + h);
            } else if (q->way == CT_LIGHT_FAULTY) {
                float u = fmodf(t + 3.1f * (float)k, 7.3f);
                on *= u < 0.9f ? 0.35f + 0.65f * (sinf(u * 47) * sinf(u * 31 + 1) > 0 ? 1.0f : 0.0f) : 1;
            }
            float dx = by[0] - at[0], dz = by[2] - at[2], far_ = dx * dx + dz * dz;
            if (far_ < 460.0f * 460.0f)
                add_lamp(d, far_, by, rgb, on * g.s3.lamps * room_at((float)q->x, (float)q->y), (float)q->reach, 0);
        }
        for (int k = 0; sc->vista && k < 2; k++) {   /* the lit walls beside its gate light the ground before them */
            float t = (float)(g.frame % 360000u) / 60.0f + 11.0f * (float)k, warm[3] = {1.0f, 0.60f, 0.22f};
            float by[3] = {(float)sc->vista->mid + (k ? 62.0f : -62.0f) + 1.2f * sinf(t * 2.3f), 46 + sinf(t * 3.1f), (float)sc->vista->foot + 20};
            add_lamp(d, 0, by, warm, g.s3.lamps * (0.95f + 0.06f * sinf(t * 4.7f) + 0.04f * sinf(t * 11.3f)), 185, 0);
        }
        fixed = n_lit;
        float pos[3], c[3], reach;   /* and the effects' */
        for (int k = 0; g.s3.fx > 0 && s3d_fx_light(k, pos, c, &reach); k++) {
            float dx = pos[0] - at[0], dz = pos[2] - at[2];
            float here = fmaxf(room_at(pos[0], pos[2] - pos[1]), room_at(pos[0], pos[2] - pos[1] + 24));
            if (here < 0.02f)
                continue;   /* (from a room that isn't shown) */
            for (int i = 0; i < 3; i++)
                c[i] *= here;
            lamp_paint = s3d_fx_paint(k);
            s3d_fx_aim(k, lamp_aim);
            add_lamp(d, 0.25f * (dx * dx + dz * dz), pos, c, g.s3.lamps * (sc->sky && lamp_paint < 0.5f ? 0.8f : 1.0f), reach,
                     lamp_paint > 0 ? fmodf(3.2f * (float)(g.frame % 360000u) / 60.0f, 6.28319f) : 0);
            lamp_paint = 0;
            memset(lamp_aim, 0, sizeof lamp_aim);
        }
        for (int k = -1; k < 2 && scan_line[5] > 0.02f; k++) {      /* (and lights what is about it) */
            const float red[3] = {1.0f, 0.13f, 0.08f}, o = 0.62f * (float)k * scan_line[3];
            const float by[3] = {scan_line[0] + (scan_line[4] > 0.5f ? 0 : o), scan_line[1] + 10, scan_line[2] + (scan_line[4] > 0.5f ? o : 0)};
            add_lamp(d, 1 + (float)abs(k), by, red, 0.42f * scan_line[5] * g.s3.lamps, 52 + 0.5f * scan_line[3], 0);
        }
        if (alarm_ > 0.01f) {
            const float red[3] = {1.0f, 0.07f, 0.04f}, by[3] = {at[0], at[1] + 70, at[2] + 20};
            add_lamp(d, 0, by, red, 0.80f * alarm_ * g.s3.lamps, 420, 0);
        }
        if (sc->prism[4] && g.s3.fx > 0) {   /* a barrier of light */
            const int16_t *p = sc->prism;
            const float blue[3] = {0.22f, 0.40f, 1.0f}, x = 0.5f * (float)(p[0] + p[2]), y = 0.5f * (float)(p[1] + p[3]), up = s3d_floor_at(sc, x, y);
            const float by[3] = {x, up + 0.45f * (float)p[4], y + up};
            add_lamp(d, 0, by, blue, 0.62f * g.s3.lamps * (0.94f + 0.06f * sinf(0.0217f * (float)(g.frame % 36000u))), 150, 0);
        }
        float amt;   /* and of lava that bursts */
        for (int k = 0; g.s3.fx > 0 && s3d_pits_light(k, pos, c, &amt, &reach); k++) {
            float dx = pos[0] - at[0], dz = pos[2] - at[2];
            if (amt > 0.01f && dx * dx + dz * dz < 420.0f * 420.0f)
                add_lamp(d, dx * dx + dz * dz, pos, c, amt * g.s3.lamps, reach, 0);
        }
        for (int k = 0; g.s3.fx > 0 && s3d_stars_light(k, pos, c, &amt, &reach); k++)
            add_lamp(d, 400, pos, c, amt * g.s3.lamps, reach, 0);
        for (int k = 0; g.s3.fx > 0 && s3d_ice_light(k, pos, c, &amt, &reach); k++)
            add_lamp(d, 0, pos, c, amt * g.s3.lamps, reach, 0);
        spell_lit = 0;
        for (int k = 0; g.s3.fx > 0 && s3d_bolt_light(k, pos, c, &amt, &reach); k++, spell_lit += 0.8f * amt)
            add_lamp(d, 0, pos, c, amt * g.s3.lamps, reach, 0);
        for (int k = 0; g.s3.fx > 0 && sc->battle && s3d_spell_light(k, pos, c, &amt, &reach); k++, spell_lit += amt > 0.3f ? amt - 0.2f : 0)
            add_lamp(d, 1.0f / (1 + 100 * amt), pos, c, amt * g.s3.lamps, reach, 0);
    }
    float want = fixed ? sc->sky ? 0.45f : 1.0f : 0.0f, lift = 1.0f;
    /* (as another place comes out of the dark its lamps burn already) */
    static uint32_t lit_map = ~0u;
    lamp_amt = lit_map != sc->map_id ? want : lamp_amt + (want - lamp_amt) * 0.08f;
    lit_map = sc->map_id;
    if (sc->mode == CT_SCENE_FIELD) {
        float m = s3d_art_level(sc);
        const float dark = 0.27f;   /* no darker than this, on average */
        dim_sky = sc->sky && (m < 0.04f ? dim_sky : m < 0.17f);
        lift = m < 0.04f ? art_lift : m < dark ? logf(dark) / logf(m) : 1.0f;
        lift = lift < 0.5f ? 0.5f : lift;
        if (sc->vista)   /* (most of it is the night sky: its lights are bright enough) */
            lift = 1 - 0.3f * (1 - lift);
        static float before = -1;   /* (a fight's spells darken the place: that is no darker art) */
        static int whose = -1;
        if (sc->battle && before > 0 && whose == (int)sc->map_id)
            lift = before;
        else
            before = lift, whose = (int)sc->map_id;
    }
    art_lift += (lift - art_lift) * 0.08f;
}

static void s3d_draw(int casters, int prog);

/* The map from straight above, for what stands in the lamps' way. */
/* Whether what runs by behind the place looks like clouds (white ones, or a
   blue night's: nothing warm, nothing plain), and their color. */
static int races(const ct_scene *s) { return s->mode == CT_SCENE_FIELD && !s->battle && s->map_id == 0x1D9; }
static int clouds_below(const ct_scene *s, float *col)
{
    if (!s->back_tiles || !s->vram || !s->cgram || s->front)
        return 0;
    float sum[3] = {0, 0, 0}, lo = 9, hi = 0;
    int n = 0;
    for (int y = 4; y < 224; y += 9)
        for (int x = 4; x < 256; x += 11, n++) {
            int w = 8 * s->back_w, h = 8 * s->back_h;
            int px = ((s->back_x + x) % w + w) % w, py = ((s->back_y + y) % h + h) % h;
            unsigned e = s->back_tiles[(py >> 3) * CT_SCENE_STRIDE + (px >> 3)];
            int u = e & 0x4000 ? px & 7 : 7 - (px & 7), r = e & 0x8000 ? 7 - (py & 7) : py & 7;
            unsigned a = s->back_chr + (e & 0x3FF) * 16u + (unsigned)r;
            unsigned p = s->vram[a & 0x7FFF], q = s->vram[(a + 8) & 0x7FFF];
            unsigned c = (p >> u & 1) | (p >> (u + 8) & 1) << 1 | (q >> u & 1) << 2 | (q >> (u + 8) & 1) << 3;
            uint16_t v = s->cgram[c ? (e >> 10 & 7) * 16 + c : 0];
            float l = 0;
            for (int k = 0; k < 3; k++) {
                float f = (float)(v >> 5 * k & 31) / 31.0f;
                sum[k] += f, l += f;
            }
            lo = l < lo ? l : lo, hi = l > hi ? l : hi;
        }
    for (int k = 0; k < 3; k++)
        col[k] = sum[k] / (float)n;
    return hi - lo > 0.02f && col[2] >= 0.94f * col[0];
}

static void draw_top(const float *look, int floors)   /* floors: with the ground itself (what falls has to land) */
{
    if (!t_top) {
        t_top = make_tex(TOP_SIZE, TOP_SIZE + WHO_TALL, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT,
                         GL_NEAREST);
        p_glGenFramebuffers(1, &fbo_top);
        p_glBindFramebuffer(GL_FRAMEBUFFER, fbo_top);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t_top, 0);
        GLenum none = GL_NONE;
        p_glDrawBuffers(1, &none);
        p_glReadBuffer(GL_NONE);
        bind_tex(0, g.s3.t_vram);
    }
    float m[16] = {0};
    m[0] = m[9] = 2.0f / TOP_SIZE;
    m[12] = m[13] = -1.0f;
    m[6] = -2.0f / 272.0f;   /* height -16 to 256 */
    m[14] = 1.0f - 32.0f / 272.0f;
    m[15] = 1.0f;
    p_glUniformMatrix4fv(U(P3_SHADOW, "uMVP"), 1, GL_FALSE, m);
    p_glBindFramebuffer(GL_FRAMEBUFFER, fbo_top);
    p_glViewport(0, 0, TOP_SIZE, TOP_SIZE);
    p_glClear(GL_DEPTH_BUFFER_BIT);
    s3d_draw(!floors, P3_SHADOW);
    /* Each one near, seen straight from the front, as large as fits. */
    float at[3], size[2];
    int first, count, solid;
    n_who = 0;
    p_glBindVertexArray(g.s3.vao[1]);
    for (int k = 0; n_who < 16 && (solid = s3d_stands(&g.s3.spr, k, at, size, &first, &count)) >= 0; k++) {
        if (!solid || !count || fabsf(at[0] - look[0]) > 300 || fabsf(at[2] - look[2]) > 260)
            continue;
        memcpy(who[n_who], at, sizeof at);
        who_size[n_who][0] = size[0] * 1.08f;
        who_size[n_who][1] = size[1] * 1.04f;
        memset(m, 0, sizeof m);
        m[0] = 1 / who_size[n_who][0];
        m[12] = -at[0] * m[0];
        m[5] = 2 / who_size[n_who][1];
        m[13] = -1 - at[1] * m[5];
        m[15] = 1;
        p_glUniformMatrix4fv(U(P3_SHADOW, "uMVP"), 1, GL_FALSE, m);
        p_glViewport(64 * n_who++, TOP_SIZE, 64, WHO_TALL);
        p_glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, (const void *)(sizeof(uint32_t) * (size_t)first));
    }
    p_glBindVertexArray(g.vao);
}
static const uint8_t *lava_map(const ct_scene *sc);
static uint32_t fog_gen, fog_id = ~0u;
static int weather_on(void);
static int falling(const ct_scene *sc);

static void s3d_upload(GLuint vbo, GLuint ebo, const s3d_mesh *m, GLenum usage)
{
    p_glBindBuffer(GL_ARRAY_BUFFER, vbo);
    p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(s3d_vertex) * (size_t)(m->nv ? m->nv : 1)),
                   m->nv ? m->v : NULL, usage);
    p_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    p_glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                   (GLsizeiptr)(sizeof(uint32_t) * (size_t)(m->ni ? m->ni : 1)),
                   m->ni ? m->idx : NULL, usage);
}

/* The color of the clouds or the mist on a room's third layer, as the
   console shows it. Returns how thick it is: how much of it is drawn. */
static int talking;   /* a text box is open */
static float vapor_color(const ct_scene *sc, float c[3])
{
    static int guess;   /* (seen only as the place came, or with a box open) */
    static uint32_t map = ~0u;
    static float col[3], thick;
    const ct_scene_layer *L = &sc->layer[2];
    int W = sc->overlay_w < 32 ? sc->overlay_w : 32, H = sc->overlay_h < 32 ? sc->overlay_h : 32;
    /* (a text box writes itself over the layer: then what it was counts) */
    static uint32_t first;
    uint32_t now = 2166136261u;
    int due = L->bpp == 2 && L->tiles && (map != sc->map_id || (!fog_held && !(g.frame & (guess ? 7 : 63))));
    for (int y = 0; due && y < H; y++)
        for (int x = 0; x < W; x++)
            now = (now ^ L->tiles[y * CT_SCENE_STRIDE + x]) * 16777619u;
    int same = now == first;   /* (as it was the last time) */
    if (due)
        first = now;
    if (due && (map != sc->map_id || same)) {
        double sum[3] = {0}, n = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
                for (int r = 0; r < 8; r += 2) {
                    unsigned w = sc->vram[(L->chr_base + (e & 0x3FFu) * 8u + (unsigned)r) & 0x7FFF];
                    for (int b = 0; b < 8; b += 2) {
                        unsigned i = (w >> b & 1) | (w >> (b + 8) & 1) << 1;
                        uint16_t k = sc->cgram[(L->pal_base + ((unsigned)e >> 10 & 7) * 4 + i) & 0xFF];
                        if (!i)
                            continue;
                        for (int j = 0; j < 3; j++)
                            sum[j] += (k >> (5 * j) & 31) / 31.0;
                        n++;
                    }
                }
            }
        /* (its colors are the box's too) */
        if (map != sc->map_id || (!talking && sc->brightness > 7)) {
            thick = W * H ? fminf(0.35f + (float)(n / (16.0 * W * H)) * 1.3f, 1.0f) : 0.0f;
            for (int j = 0; j < 3; j++)
                col[j] = n > 0 ? (float)(sum[j] / n) : 0.0f;
            guess = talking || map != sc->map_id;
        }
        map = sc->map_id;
    }
    for (int j = 0; j < 3; j++)
        c[j] = col[j];
    return guess ? 0 : thick;   /* (the box's own colors are no smoke) */
}

/* Whether a room's third layer is one picture, not a pattern: its ends
   don't meet, across (1) or down (2). */
static int overlay_once(const ct_scene *sc)
{
    static uint32_t map = ~0u;
    static int once;
    const ct_scene_layer *L = &sc->layer[2];
    if (L->bpp != 2 || !L->tiles || sc->overlay_w != 32 || sc->overlay_h != 32)
        return 0;
    if (map == sc->map_id && (fog_held || g.frame & 63))
        return once;
    map = sc->map_id;
    int differ[2] = {0, 0}, some[2] = {0, 0};
    for (int k = 0; k < 256; k++) {
        int on[4];
        for (int j = 0; j < 4; j++) {   /* left, right, top, foot */
            int x = j == 0 ? 0 : j == 1 ? 255 : k, y = j == 2 ? 0 : j == 3 ? 255 : k;
            uint16_t e = L->tiles[y / 8 * CT_SCENE_STRIDE + x / 8];
            unsigned v = e & 0x8000 ? 7 - (y & 7) : y & 7, u = e & 0x4000 ? x & 7 : 7 - (x & 7);
            unsigned w = sc->vram[(L->chr_base + (e & 0x3FFu) * 8u + v) & 0x7FFF];
            on[j] = (w >> u & 1) | (w >> (u + 8) & 1) << 1;
        }
        for (int a = 0; a < 2; a++) {
            differ[a] += on[2 * a] != on[2 * a + 1];
            some[a] += on[2 * a] || on[2 * a + 1];
        }
    }
    once = (3 * differ[0] > some[0] && some[0] > 12 ? 1 : 0) | (3 * differ[1] > some[1] && some[1] > 12 ? 2 : 0);
    return once;
}

/* Whether a room's third layer is the shade of its things, painted for the
   flat view: here and there on the map, lying still on it, and taking light
   away. The things here are solid and the light makes that itself. */
static int painted_shade(const ct_scene *sc)
{
    static uint32_t map = ~0u;
    static int part, first;   /* how much of the map it is on, percent; one of its entries */
    const ct_scene_layer *L = &sc->layer[2];
    int W = sc->overlay_w, H = sc->overlay_h;
    if (L->bpp != 2 || W < 2 * sc->map_w || H < 2 * sc->map_h || fog_mode == 3)
        return 0;
    if (map != sc->map_id || (!fog_held && !(g.frame & 63))) {
        long n = 0;
        map = sc->map_id;
        first = -1;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
                uint32_t a = (L->chr_base + (e & 0x3FFu) * 8u) & 0x7FFF;
                int px = 0;
                for (int r = 0; r < 8; r++) {
                    unsigned w = sc->vram[(a + (unsigned)r) & 0x7FFF];
                    for (w = (w | w >> 8) & 0xFF; w; w &= w - 1)
                        px++;
                }
                n += px;
                if (px >= 48)
                    first = e;
            }
        part = (int)(100 * n / (64L * W * H));
    }
    if (part > 30 || first < 0)
        return 0;
    uint32_t a = (L->chr_base + ((unsigned)first & 0x3FFu) * 8u) & 0x7FFF;
    unsigned w = 0;
    for (int r = 0; r < 8 && !(w & 0xFF) && !(w >> 8); r++)
        w = sc->vram[(a + (unsigned)r) & 0x7FFF];
    int bit = 7;
    while (bit > 0 && !((w >> bit | w >> (bit + 8)) & 1))
        bit--;
    unsigned c = (w >> bit & 1) | (w >> (bit + 8) & 1) << 1;
    uint16_t k = sc->cgram[(L->pal_base + ((unsigned)first >> 10 & 7) * 4 + c) & 0xFF];
    int r = k & 31, gr = k >> 5 & 31, b = k >> 10 & 31, top = r > gr ? r : gr, low = r < gr ? r : gr;
    top = b > top ? b : top;
    low = b < low ? b : low;
    return fog_mode == 4 ? top - low <= 6 : top <= 7;
}

/* ---- the weather (weather.vert) ---- */
static int weather_on(void) { return user_weather && g.s3.weather > 0; }
static int falling(const ct_scene *sc)   /* it snows or rains here */
{
    return sc->mode == CT_SCENE_FIELD && (sc->vapor == CT_VAPOR_SNOW || sc->vapor == CT_VAPOR_RAIN);
}
/* How the air moves, px a second over the map: as the console's picture of
   the weather does over its own, so that its gusts are these too. */
static float blow[2], carried[12][3];   /* carried: how far, one for each kind */
static void weather_wind(const ct_scene *sc)
{
    static int32_t last[4];
    static uint32_t map = ~0u;
    int d[2] = {(int)(sc->overlay_x - last[0]), (int)(sc->overlay_y - last[1])};
    int c[2] = {(int)(sc->camera_x - last[2]), (int)(sc->camera_y - last[3])};
    last[0] = sc->overlay_x, last[1] = sc->overlay_y, last[2] = sc->camera_x, last[3] = sc->camera_y;
    if (!falling(sc))
        return;
    if (map != sc->map_id) {
        map = sc->map_id;
        blow[0] = blow[1] = 0;
        return;
    }
    for (int k = 0; k < 2; k++) {
        int size = 8 * (k ? sc->overlay_h : sc->overlay_w);
        if (size > 0)
            d[k] = ((d[k] + size / 2) % size + size) % size - size / 2;
        float v = 60.0f * (float)(c[k] - d[k]);
        if (abs(d[k]) < 40 && abs(c[k]) < 24)
            blow[k] += (clampf(v, -420, 420) - blow[k]) * 0.06f;
    }
}

#include "hd2d_hours.h"

typedef struct { int kind, n; float size, amt, col[3], v[3], high; int where; } weather_what;
static void weather_draw(const weather_what *w, int slot, const float *at, const float reach[2])
{
    int P = P3_WEATHER;
    const float box[3] = {2 * reach[0], w->high, 2 * reach[1]};
    for (int k = 0; k < 3; k++)
        carried[slot][k] = fmodf(carried[slot][k] + w->v[k] / 60.0f, 8 * box[k]);
    p_glUniform4f(U(P, "uKind"), (float)w->kind, (float)(g.frame % 216000u) / 60.0f, w->size, w->amt);
    p_glUniform3f(U(P, "uBox"), at[0], at[1] - 24.0f, at[2]);
    p_glUniform3f(U(P, "uBoxSize"), box[0], box[1], box[2]);
    p_glUniform3f(U(P, "uGone"), carried[slot][0], carried[slot][1], carried[slot][2]);
    p_glUniform3f(U(P, "uBlow"), w->v[0], w->v[1], w->v[2]);
    p_glUniform1i(U(P, "uWhere"), w->where);
    p_glUniform3f(U(P, "uColor"), w->col[0], w->col[1], w->col[2]);
    p_glDrawArrays(GL_TRIANGLES, 0, 6 * w->n);
}

/* Lightning: now and then, never twice alike; a strike is two or three
   quick flashes that die away. Returns how bright it is; L: from where. */
static float snow_amt, rain_amt;
static float strike_[4];   /* lightning, the last frame's: from where, how bright (metal shows it) */
static float lightning(float storm, float L[3])
{
    static float wait = 5, t = 9, from, high, second, third;
    static uint32_t r = 0x6C8E9CF5u;
#define ROLL (r ^= r << 13, r ^= r >> 17, r ^= r << 5, (float)(r >> 8) / 16777216.0f)
    if (storm < 0.3f || g.s3.storm <= 0)
        return 0;
    t += 1.0f / 60;
    if ((wait -= 1.0f / 60) < 0) {
        t = 0;
        from = 3.14159f * (1.05f + 0.9f * ROLL);   /* behind what one sees, or from a side */
        high = 0.45f + 0.35f * ROLL;
        second = 0.10f + 0.14f * ROLL;
        third = second + 0.10f + 0.3f * ROLL;
        wait = 8 + 17 * ROLL * ROLL + 4 * ROLL;
    }
#undef ROLL
    L[0] = cosf(from) * cosf(high);
    L[1] = sinf(high);
    L[2] = (from > 4.0f && from < 5.4f ? 0.55f : 1.0f) * sinf(from) * cosf(high);
    if (g.s3.storm > 1.5f)
        return storm;
    float f = expf(-t * 9) + (t > second ? 0.75f * expf(-(t - second) * 7) : 0) + (t > third ? 0.5f * expf(-(t - third) * 4.5f) : 0);
    return f < 0.01f ? 0 : storm * (f > 1 ? 1 : f);
}

static struct { int kind; float rain, walls, flash; long frame;  float size, way_out; } sound_ = {.frame = -1000};
static void sound_step(const ct_scene *sc, float flash)
{
    static int out_wet;   /* it was a place with showers that one came in from */
    int field = sc->mode == CT_SCENE_FIELD, home = field && sc->mood == CT_MOOD_HOME;
    if (field && sc->sky)
        out_wet = showers_here(sc) || (out_wet && sc->battle);
    sound_.kind = !field || sc->sky ? ACOUSTICS_OPEN : home ? ACOUSTICS_ROOM : sc->mood == CT_MOOD_CAVE || sc->mood == CT_MOOD_HOT ? ACOUSTICS_CAVE
                : sc->mood == CT_MOOD_MACHINE ? ACOUSTICS_METAL : sc->mood == CT_MOOD_STONE || sc->mood == CT_MOOD_GLOOM ? ACOUSTICS_HALL : ACOUSTICS_OPEN;
    sound_.rain = out_wet && (home || (field && sc->sky)) ? shower : 0;
    sound_.walls = home ? 1.0f : 0.0f;
    sound_.flash = flash;
    /* How big it is about one, and how near a way out. */
    static uint32_t at_ = ~0u;
    if (field && sc->cells && (at_ != sc->map_id || g.frame % 20 == 0)) {
        int cx = (sc->camera_x + 128) >> 4, cy = (sc->camera_y + 112) >> 4, open = 0;
        float near_ = 400;
        for (int y = cy - 10; y <= cy + 10; y++)
            for (int x = cx - 13; x <= cx + 13; x++)
                if (x >= 0 && y >= 0 && x < sc->map_w && y < sc->map_h) {
                    const ct_scene_cell *c = &sc->cells[y * CT_SCENE_MAX_CELLS + x];
                    open += c->cls == CT_CELL_FLOOR;
                    if (c->flags & CT_CELL_EVENT)
                        near_ = fminf(near_, 16 * hypotf((float)(x - cx), (float)(y - cy)));
                }
        at_ = sc->map_id;
        sound_.size = clampf((float)(open - 30) / 230.0f, 0, 1);
        sound_.way_out = clampf(1.15f - near_ / 190.0f, 0, 1);
    }
    sound_.frame = (long)g.frame;
}
int hd2d_sound(int *kind, float *rain, float *walls, float *flash, float *size, float *way_out)
{
    if ((long)g.frame - sound_.frame > 20)
        return 0;
    *kind = sound_.kind, *rain = sound_.rain, *walls = sound_.walls, *flash = sound_.flash, *size = sound_.size, *way_out = sound_.way_out;
    return 1;
}

static float stony(const ct_scene *sc);
/* What falls and drifts here now. */
static int weather_list(const ct_scene *sc, float amt, weather_what *w)
{
    int n = 0, field = sc->mode == CT_SCENE_FIELD;
    float c[3] = {0}, on = falling(sc) && (fog_mode || g.s3.weather > 1.5f) && weather_on() ? 1.0f : 0.0f, more = field ? 1.0f : 0.55f;
    if (on > 0)
        vapor_color(sc, c);
    float light = (c[0] + c[1] + c[2]) / 3, snow = snow_amt, rain = rain_amt;
    snow += ((sc->vapor == CT_VAPOR_SNOW ? on : 0) - snow) * 0.03f;
    float mine = showers_here(sc) ? shower : 0;
    if (mine > 0.01f) {   /* (a shower goes with the wind, and is there when one comes) */
        static uint32_t at_ = ~0u;
        float wd[2];
        s3d_wind(wd);
        blow[0] += (1.5f * wd[0] - blow[0]) * 0.03f;
        if (at_ != sc->map_id)
            at_ = sc->map_id, rain = mine;
    }
    rain += ((mine > 0.01f ? mine : sc->vapor == CT_VAPOR_RAIN ? on * (g.s3.weather > 1.5f ? 1 : clampf(light / 0.05f, 0, 1)) : 0) - rain) * 0.03f;
    snow_amt = snow;
    rain_amt = rain;
    if (snow > 0.02f && field) {   /* near flakes and far ones, and what the wind drives along */
        float gust = clampf((fabsf(blow[0]) - 90) / 120, 0, 1), wx = blow[0] * (0.10f + 0.9f * gust), wz = 0.06f * blow[1];
        w[n++] = (weather_what){0, (int)(2600 * snow), 1.05f, 0.85f * amt, {0.95f, 0.97f, 1}, {wx * 0.8f + 4, -19 - 20 * gust, wz + 1.5f}, 200};
        w[n++] = (weather_what){7, (int)(1000 * snow), 0.95f, 0.8f * amt, {0.93f, 0.96f, 1}, {wx * 1.3f + 7, -6.5f - 8 * gust, wz + 2.5f}, 170};
    }
    if (rain > 0.02f && field) {
        float vx = clampf(blow[0], -160, 160);
        w[n++] = (weather_what){1, (int)(5200 * rain), 0.40f, 0.62f * amt, {0.70f, 0.80f, 0.90f}, {vx, -430, 24}, 230};
        w[n++] = (weather_what){2, (int)(600 * rain), 1.2f, 0.55f * amt, {0.78f, 0.86f, 0.94f}, {vx, -430, 24}, 230};
        w[n++] = (weather_what){3, (int)(5 * 520 * rain), 0.55f, 0.85f * amt, {0.82f, 0.89f, 0.96f}, {vx, -430, 24}, 230};
    }
    if (!field && weather_on()) {   /* each age's own air (where: 1 over frozen land, 2 near fire) */
        float t = (float)(g.frame % 360000u) / 60.0f, gust = clampf(0.75f * sinf(0.23f * t) + 0.45f * sinf(0.61f * t + 2) + 0.2f * sinf(1.9f * t) - 0.25f, 0, 1);
        int c_ = sc->climate;
        /* not everywhere: in some stretches of the land, and there not always */
        float u = (float)sc->camera_x / 210.0f, z = (float)sc->camera_y / 170.0f;
        float here = 0.5f + 0.28f * sinf(u + 1.7f * sinf(0.6f * z + 0.013f * t) + 0.021f * t) + 0.22f * sinf(1.3f * z - 0.7f * u + 2 - 0.017f * t);
        here = clampf((here - 0.52f) / 0.18f, 0, 1);
        amt *= here * here * (3 - 2 * here);
        if (amt < 0.01f)
            c_ = CT_CLIMATE_NONE;
        if (c_ == CT_CLIMATE_RUINED) {
            w[n++] = (weather_what){0, 2200, 0.72f, (0.42f + 0.33f * gust) * amt, {0.74f, 0.62f, 0.54f}, {34 + 190 * gust, -9, 10 + 26 * gust}, 150, 0};
            w[n++] = (weather_what){6, 1100, 1.05f, 0.75f * amt, {0.68f, 0.64f, 0.63f}, {20 + 60 * gust, -8, 6}, 150, 0};
            w[n++] = (weather_what){8, 30, 66, (0.24f + 0.26f * gust) * amt, {0.52f, 0.40f, 0.35f}, {26 + 60 * gust, 0, 5}, 40, 0};
        } else if (c_ != CT_CLIMATE_NONE && c_ != CT_CLIMATE_ENCHANTED) {
            int deep = c_ == CT_CLIMATE_FROZEN;   /* (snow wherever the land is white, in any age) */
            float wx = deep ? 12 + 165 * gust : 8 + 20 * gust;
            w[n++] = (weather_what){0, deep ? 2600 : 1700, 0.85f, 0.85f * amt, {0.95f, 0.97f, 1}, {wx, -19 - 16 * gust, 4 + 0.15f * wx}, 170, 1};
            w[n++] = (weather_what){7, deep ? 1300 : 800, 0.8f, 0.8f * amt, {0.93f, 0.96f, 1}, {0.8f * wx, -7, 3}, 150, 1};
            if (deep)
                w[n++] = (weather_what){8, 24, 58, (0.10f + 0.28f * gust) * amt, {0.80f, 0.86f, 0.93f}, {16 + 90 * gust, 0, 6}, 40, 1};
        }
        if (c_ == CT_CLIMATE_FAIR) {
            w[n++] = (weather_what){5, 420, 0.95f, 0.75f * amt, {1, 0.98f, 0.90f}, {9 + 12 * gust, 1.2f, 2}, 90, 3};
            w[n++] = (weather_what){4, 9, 1.7f, amt, {0.58f, 0.74f, 0.28f}, {16 + 14 * gust, -12, 5}, 120, 3};
        } else if (c_ == CT_CLIMATE_MISTY) {
            w[n++] = (weather_what){8, 36, 72, 0.42f * amt, {0.74f, 0.80f, 0.84f}, {7, 0, 1.5f}, 34, 3};
            w[n++] = (weather_what){4, 10, 1.8f, amt, {0.86f, 0.52f, 0.18f}, {14 + 12 * gust, -13, 4}, 120, 3};
        } else if (c_ == CT_CLIMATE_PRIMEVAL) {
            w[n++] = (weather_what){5, 520, 1.0f, 0.80f * amt, {0.96f, 0.97f, 0.60f}, {4, 1.0f, 1.5f}, 80, 3};
            w[n++] = (weather_what){8, 24, 62, 0.26f * amt, {0.86f, 0.90f, 0.78f}, {4, 0, 1}, 40, 3};
            w[n++] = (weather_what){9, 900, 1.2f, amt, {1, 0.46f, 0.12f}, {5, 15, 2}, 110, 2};
            w[n++] = (weather_what){6, 300, 0.9f, 0.6f * amt, {0.24f, 0.20f, 0.20f}, {7, 9, 2}, 130, 2};
        } else if (c_ == CT_CLIMATE_ENCHANTED) {
            w[n++] = (weather_what){9, 260, 1.5f, 0.85f * amt, {1, 0.80f, 0.35f}, {2, 5, 1}, 110, 0};
            w[n++] = (weather_what){9, 120, 1.3f, 0.7f * amt, {0.50f, 0.82f, 1}, {-2, 7, 1}, 110, 0};
        } else if (c_ == CT_CLIMATE_DOOMED) {
            w[n++] = (weather_what){9, 420, 1.3f, amt, {1, 0.36f, 0.10f}, {12 + 20 * gust, 12, 4}, 120, 0};
            w[n++] = (weather_what){6, 900, 1.1f, 0.75f * amt, {0.30f, 0.24f, 0.24f}, {16 + 24 * gust, -6, 5}, 150, 0};
        }
    }
    uint32_t life = user_life && g.s3.life > 0 ? sc->life : 0;
    int air_ = life ? s3d_air_now() : AIR_CLEAR;
    float wind[2];
    s3d_wind(wind);
    if (air_ == AIR_LEAVES) {
        static float leaf[3];   /* off its own trees, one now and then */
        static int have;
        static uint32_t of = ~0u;
        if (of != sc->map_id || g.frame % 64 == 0)
            have = s3d_leaf_color(sc, leaf), of = sc->map_id;
        if (have)
            w[n++] = (weather_what){4, 5, 1.9f, amt, {leaf[0], leaf[1], leaf[2]}, {13 + 0.8f * wind[0], -17, 4 + 0.8f * wind[1]}, 150};
    }
    if (air_ == AIR_FOG) {   /* banks of it, low, that come and go */
        float t = (float)(g.frame % 360000u) / 60.0f;
        w[n++] = (weather_what){8, 20, 58, (0.26f + 0.10f * sinf(0.09f * t)) * amt, {0.70f, 0.76f, 0.80f}, {5 + 0.3f * wind[0], 0, 1.5f + 0.3f * wind[1]}, 40};
    }
    if (life & CT_LIFE_DUST && air_ == AIR_MOTES)
        w[n++] = (weather_what){5, 420, 0.80f, 0.34f * amt, {1, 0.93f, 0.78f}, {1.5f, -1.6f, 0.8f}, 90};
    if (life & CT_LIFE_SPORES && air_ == AIR_MOTES) {   /* they hang in the air, and shine a little */
        w[n++] = (weather_what){9, 46, 1.0f, 0.55f * amt, {0.40f, 1, 0.78f}, {1.2f, 1.6f, 0.6f}, 90};
        w[n++] = (weather_what){5, 110, 0.7f, 0.40f * amt, {0.86f, 0.95f, 0.66f}, {-1.0f, 1.1f, 0.5f}, 90};
    }
    if (life & CT_LIFE_ASH && air_ == AIR_MOTES)
        w[n++] = (weather_what){6, (int)(260 * more), 0.8f, 0.5f * amt, {0.62f, 0.56f, 0.52f}, {14, -7, 5}, 150};
    if (life & CT_LIFE_SNOW && weather_on())
        w[n++] = (weather_what){7, 800, 0.8f, 0.8f * amt, {0.96f, 0.98f, 1}, {5, -9, 2}, 150};
    return n;
}

/* Geometry and the console's state for this frame. */
static float vista_row(const ct_scene *sc)
{
    return g.s3.look[1] != 0 ? g.s3.look[1] : (float)sc->camera_y + 112.0f;
}

/* What the water of this place does, or the dark below it: one picture for
   the shader, looked at pixel by pixel. */
static int ground_due;
static void ground_map(const ct_scene *sc)
{
    ground_due = 0;
    no_water = 0;
    bind_tex(0, g.s3.t_flow);
    const uint8_t *wet = s3d_water_map(sc);
    if (sc->lava)
        wet = lava_map(sc);
    if (sc->sewer)
        wet = s3d_sewer_map(sc), masonry[3] = 0;
    if (!sc->sewer && !sc->water && !sc->lava && !sc->sky && !sc->front && !sc->vista && !sc->back_tiles && (stony(sc) >= 1 || (sc->mood == CT_MOOD_CAVE && sc->rocky))) {
        const uint8_t *under = s3d_below_map(sc, masonry);
        below_px = under, below_rows = 0;
        n_sink = under ? s3d_sinks(sink_at, sand_ink) : 0;
        wet = NULL;
        no_water = 1;   /* (its texture tells of the dark below here) */
    }
    if (wet)
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 8 * CT_SCENE_STRIDE, 8 * CT_SCENE_STRIDE, GL_RGBA,
                          GL_UNSIGNED_BYTE, wet);
}

/* The world map's clouds seen from above, 4 px a texel: how near the middle of
   one (r) and how tall it is there (g). The console repeats the same few in
   rows; here each map has a sky of its own, strewn by chance: puffs, heaps and
   long banks, each of many round parts. sky.frag builds them up from that. */
static int cover_on;
static float cover_col[3];
static float cover_rnd(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(*s >> 8) / 16777216.0f;
}
static void cover_update(const ct_scene *sc)
{
    static uint32_t last = ~0u;
    cover_on = sc->overlay_blend && sc->layer[2].present && sc->map_w * 8 == 4 * COVER_W && sc->map_h * 8 == 4 * COVER_H;
    if (!cover_on)
        return;
    int dark = sc->mood == CT_MOOD_GLOOM;
    for (int k = 0; k < 3; k++)
        cover_col[k] = dark ? 0.50f + 0.05f * (float)k : 1.0f;
    if (sc->map_id == last)
        return;
    last = sc->map_id;
    static float c[COVER_H][COVER_W], tall[COVER_H][COVER_W];
    static float firm[COVER_H][COVER_W];
    static uint8_t px[COVER_H][COVER_W][4];
    memset(c, 0, sizeof c);
    memset(tall, 0, sizeof tall);
    memset(firm, 0, sizeof firm);
    uint32_t seed = sc->map_id * 7919u + 17u;
    for (int k = 0; k < 8; k++)
        cover_rnd(&seed);
    int n = dark ? 30 : 25;
    for (int k = 0; k < n; k++) {
        float x = cover_rnd(&seed) * COVER_W, y = cover_rnd(&seed) * COVER_H, z = cover_rnd(&seed);
        float size = 2.4f + 9.5f * z * z * z;   /* (most of them small) */
        float way = (cover_rnd(&seed) - 0.5f) * 1.5f, drawn = 1.1f + 2.2f * cover_rnd(&seed) * cover_rnd(&seed);
        float thick = (float)((k * 7 + 3) % 10) / 9.0f;   /* (as many thin ones as solid ones) */
        int parts = 3 + (int)(size * 1.3f);
        for (int q = 0; q < parts; q++) {
            float u = (cover_rnd(&seed) + cover_rnd(&seed) - 1) * size * drawn, v = (cover_rnd(&seed) + cover_rnd(&seed) - 1) * size * 0.75f;
            float mid = 1 - fabsf(u) / (size * drawn + 0.01f), r = (0.30f + 0.45f * cover_rnd(&seed)) * size * (0.45f + 0.55f * mid) + 1.3f;
            float px_ = x + u * cosf(way) - v * sinf(way), py_ = y + u * sinf(way) + v * cosf(way);
            float high = clampf((0.30f + r / 9.5f) * (0.7f + 0.5f * cover_rnd(&seed)), 0.28f, 1.0f);
            int R = (int)ceilf(r * 1.6f);
            for (int j = -R; j <= R; j++)
                for (int i_ = -R; i_ <= R; i_++) {
                    int X = (int)floorf(px_) + i_, Y = (int)floorf(py_) + j;
                    float dx = (float)X + 0.5f - px_, dy = (float)Y + 0.5f - py_, d = (dx * dx + dy * dy) / (r * r);
                    if (d >= 2.5f)
                        continue;
                    float e = 1 - d / 2.5f;
                    X = ((X % COVER_W) + COVER_W) % COVER_W;
                    Y = ((Y % COVER_H) + COVER_H) % COVER_H;
                    e *= e;
                    tall[Y][X] += e * high;
                    firm[Y][X] += e * thick;
                    c[Y][X] += e;
                }
        }
    }
    for (int y = 0; y < COVER_H; y++)
        for (int x = 0; x < COVER_W; x++) {
            float e = c[y][x];
            px[y][x][0] = (uint8_t)(255 * (1 - expf(-1.5f * e)));
            px[y][x][1] = (uint8_t)(255 * (e > 0 ? clampf(tall[y][x] / e, 0, 1) : 0));
            px[y][x][2] = (uint8_t)(255 * (e > 0 ? clampf(firm[y][x] / e, 0, 1) : 0));
        }
    bind_tex(0, g.s3.t_cover);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, COVER_W, COVER_H, GL_RGBA, GL_UNSIGNED_BYTE, px);
}

static void s3d_update(const ct_scene *sc)
{
    prof_fight = sc->battle;
    s3d_hole = 0;
    math_update(sc);
    s3d_params p = {g.s3.hmax, 1.0f, 1};
    float tilt = g.s3.tilt * 3.14159265f / 180.0f;
    /* Upright things are foreshortened by sin(tilt), floors by cos(tilt):
       sprites taller by their ratio keep the proportions they were drawn
       with (walls keep the map's grid instead). */
    float st = tilt > 0.1f ? cosf(tilt) / sinf(tilt) : 1.4f;
    if (sc->mode == CT_SCENE_FIELD && sc->vista) {
        float at[3];
        s3d_vista_view(sc, vista_row(sc), at, &tilt);
        st = cosf(tilt) / sinf(tilt);
    }
    if (sc->mode == CT_SCENE_FIELD && sc->front)
        st = 1;
    p.tilt = tilt;
    p.stretch = g.s3.stretch > 0 ? g.s3.stretch : st < 1.0f ? 1.0f : st > 1.4f ? 1.4f : st;

    bind_tex(0, g.s3.t_vram);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 128, GL_RED_INTEGER, GL_UNSIGNED_SHORT,
                      sc->vram);
    /* the parts of objects drawn whole, below it (scene3d.frag S3D_PART) */
    int whole = sc->mode == CT_SCENE_FIELD && sc->part_chr && sc->part_pal;
    for (int k = 0; whole && k < sc->n_objects; k++)
        if (sc->object[k].n_parts)
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 128 + k * PART_ROWS, 256, PART_ROWS,
                              GL_RED_INTEGER, GL_UNSIGNED_SHORT,
                              sc->part_chr + k * CT_SCENE_PART_WORDS);
    /* A place's colors that step a little up and down (firelight on leaves and
       bark) go there smoothly: in steps, what they light blinks. */
    static float eased[128][3];
    static uint16_t was_[128];   /* (colors handed on along a row are a picture that moves: those stay crisp) */
    static uint8_t handed[128];
    static uint32_t eased_map;
    int anew = eased_map != sc->map_id + 1u || sc->mode != CT_SCENE_FIELD;
    eased_map = sc->map_id + 1u;
    for (int k = 1; k < 128; k++) {
        handed[k] = !anew && handed[k];
        for (int j = -3; j <= 3 && !anew && sc->cgram[k] != was_[k]; j++)
            if (j && k + j > 0 && k + j < 128 && (k + j) >> 4 == k >> 4 && sc->cgram[k] == was_[k + j])
                handed[k] = 1;
    }
    memcpy(was_, sc->cgram, sizeof was_);
    /* Where the dark is called the place never gets brighter than it was. */
    static uint16_t kept[128];
    int dark_ = sc->battle && sc->spell & CT_SPELL_DARK && g.s3.fx > 0;
    int cast_ = sc->battle && sc->spell_by != 0xFF && g.s3.fx > 0;      /* (and by any other move only a little: its own light is in the scene) */
    if (!cast_)
        memcpy(kept, sc->cgram, sizeof kept);
    /* (A blow lifts every color for a moment, black too: what was black between
       the rooms, and the outlines, stay so, or all that isn't there shows.) */
    static uint8_t has_color[128];   /* (pictures it had some: a flame's goes on and off, a blow is short) */
    static uint16_t calm_pal[128];   /* (as it was last, out of a fight) */
    static uint32_t calm_map;
    static int lit_for;   /* how long the place was seen: a fight may start straight out of the dark */
    uint32_t calm_now = sc->mode == CT_SCENE_FIELD ? sc->map_id + 1u : 0;
    if (calm_map != calm_now)
        memset(has_color, 0, sizeof has_color), memset(calm_pal, 0, sizeof calm_pal), calm_map = calm_now, lit_for = 0;
    int lit_ = 0;
    for (int k = 0; k < 128; k++)
        lit_ += (sc->cgram[k] & 0x739C) != 0;
    lit_for += lit_ > 8 && sc->brightness && lit_for < 90 ? sc->battle ? 1 : 30 : 0;
    if (!sc->battle || lit_for == 30)
        memcpy(calm_pal, sc->cgram, sizeof calm_pal);
    for (int k = 0; k < 128; k++) {
        if (sc->cgram[k] & 0x739C)
            has_color[k] += has_color[k] < 90 ? sc->battle ? 1 : 30 : 0;
        else if (has_color[k] < 90)
            has_color[k] = 0;
    }
    uint8_t pal[256 * 4];
    for (int k = 0; k < 256; k++) {
        uint16_t c = sc->cgram[k];
        if (k < 128 && sc->battle && calm_map && lit_for >= 90 && has_color[k] < 90 && !(c & 0x4210))   /* (not where all ends in white) */
            c = calm_pal[k] & 0x739C ? 0 : calm_pal[k];
        if (cast_ && k >= 16 && k < 128) {
            unsigned o = 0;
            for (int i = 0; i < 15; i += 5) {
                unsigned was = kept[k] >> i & 31, is = (unsigned)c >> i & 31, most = was + (dark_ ? 0 : (31 - was) / 4);
                o |= (is < most ? is : most) << i;
            }
            c = (uint16_t)o;
        }
        pal[k * 4 + 0] = (uint8_t)((c & 31) * 255 / 31);
        pal[k * 4 + 1] = (uint8_t)((c >> 5 & 31) * 255 / 31);
        pal[k * 4 + 2] = (uint8_t)((c >> 10 & 31) * 255 / 31);
        for (int i = 0; i < 3 && k > 0 && k < 128; i++) {
            float to = (float)pal[k * 4 + i], by = to - eased[k][i];
            eased[k][i] = anew || handed[k] || fabsf(by) > 52 || fabsf(by) < 0.6f ? to : eased[k][i] + 0.16f * by;
            pal[k * 4 + i] = (uint8_t)(eased[k][i] + 0.5f);
        }
        for (int i = 0; i < 3 && k < 128; i++)
            pal[k * 4 + i] = (uint8_t)clampf((float)pal[k * 4 + i] + 255.0f * wash[i], 0, 255);
        pal[k * 4 + 3] = 255;
    }
    memcpy(pal_shown, pal, sizeof pal_shown);
    bind_tex(0, g.s3.t_cgram);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, pal);
    for (int k = 0; whole && k < sc->n_objects; k++) {
        if (!sc->object[k].n_parts)
            continue;
        for (int i = 0; i < 16; i++) {
            uint16_t c = sc->part_pal[k * 16 + i];
            pal[i * 4 + 0] = (uint8_t)((c & 31) * 255 / 31);
            pal[i * 4 + 1] = (uint8_t)((c >> 5 & 31) * 255 / 31);
            pal[i * 4 + 2] = (uint8_t)((c >> 10 & 31) * 255 / 31);
        }
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, (k & 15) * 16, 1 + k / 16, 16, 1, GL_RGBA,
                          GL_UNSIGNED_BYTE, pal);
    }

    uint32_t eh = s3d_empty_hash(sc);
    int fresh = 0;
    /* A layer may be off while a place fades in: once it's there the map is made again with it. */
    static unsigned made_of;
    unsigned layers_on = (sc->layer[0].present ? 1u : 0u) | (sc->layer[1].present ? 2u : 0u);
    if (!g.s3.have_map || (layers_on & ~made_of) || sc->map_generation != g.s3.map_gen || eh != g.s3.empty_hash ||
        sc->mode != g.s3.map_mode || g.model_built != g.model_gen) {
        /* port: asset packs' models: their cell hook first, then (below,
           once the map's heights are known) their triangles */
        if (g.model_fn)
            g.model_fn(g.model_user, sc, NULL);
        if ((sc->mode == CT_SCENE_WORLD ? s3d_build_world(sc, &g.s3.map)
                                        : s3d_build_map(sc, &p, &g.s3.map)) < 0)
            fprintf(stderr, "hd2d: out of memory for the 3D map\n");
        const uint8_t *craft = s3d_craft(sc);
        craft_on = craft != NULL;
        if (craft) {
            bind_tex(5, g.s3.t_edges);
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, S3D_EDGE_ROW * 8, S3D_CRAFT, S3D_CRAFT, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, craft);
        }
        hd2d_models mo;
        memset(&mo, 0, sizeof mo);
        if (g.model_fn && g.model_fn(g.model_user, sc, &mo) > 0)
            models_upload(&mo);
        else
            models_free();
        g.model_built = g.model_gen;
        if (sc->mode == CT_SCENE_WORLD) {   /* the ground's normals */
            int nw, nh;
            const uint8_t *n = s3d_world_normals(&nw, &nh);
            bind_tex(0, g.s3.t_world_nrm);
            p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, nw, nh, 0, GL_RGBA, GL_UNSIGNED_BYTE, n);
        }
        p_glBindVertexArray(g.s3.vao[0]);
        s3d_upload(g.s3.vbo[0], g.s3.ebo[0], &g.s3.map, GL_STATIC_DRAW);
        g.s3.map_ni = g.s3.map.ni;
        n_beams = sc->mode == CT_SCENE_FIELD ? s3d_windows(beams) : 0;
        if (sc->mode == CT_SCENE_FIELD) {
            place_lamps(sc);
            torch_age = panel_age = n_panels = 0;
            masonry[3] = 0;
            no_water = 1;
            below_px = NULL;
            n_sink = 0;
            ground_due = 1;   /* (what its water does, and the dark below: a frame of their own) */
            int rows;
            const uint32_t *bare = s3d_plain_map(&rows);
            bind_tex(0, g.s3.t_plain);
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 16, rows, GL_RED_INTEGER, GL_UNSIGNED_INT, bare);
        } else {
            bind_tex(0, g.s3.t_shore);
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, CT_SCENE_WORLD_STRIDE, CT_SCENE_WORLD_STRIDE, GL_RGBA,
                              GL_UNSIGNED_BYTE, s3d_world_shores());
        }
        g.s3.map_ni_floor = g.s3.map.ni_floor;
        g.s3.map_gen = sc->map_generation;
        made_of = layers_on;
        fresh = 1;
        g.s3.map_mode = sc->mode;
        g.s3.empty_hash = eh;
        g.s3.have_map = 1;
    }
    if (ground_due && sc->mode == CT_SCENE_FIELD && (!fresh || sc->lava))
        ground_map(sc);
    rooms_update(sc, fresh);
    seams_update(sc, fresh);
    if (sc->mode == CT_SCENE_WORLD) {   /* the overlay's tilemap; sprites wait for the camera */
        cover_update(sc);
        fog_id = ~0u;
        bind_tex(0, g.s3.t_overlay);
        if (sc->layer[2].present && sc->layer[2].tiles && sc->overlay_h <= 128)
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, CT_SCENE_WORLD_STRIDE, sc->overlay_h,
                              GL_RED_INTEGER, GL_UNSIGNED_SHORT, sc->layer[2].tiles);
    } else {
        p.fx = g.s3.fx > 0;
        if (s3d_flames_step(sc, &g.s3.map, fresh)) {
            int rows;
            s3d_plain_map(&rows);
            bind_tex(0, g.s3.t_plain);
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, rows, 16, FLAME_ROWS, GL_RED_INTEGER, GL_UNSIGNED_INT, s3d_flame_map());
        }
        s3d_build_sprites(sc, &p, &g.s3.spr);
        if (sc->mode == CT_SCENE_FIELD && sc->front)   /* in the picture's plane, who is further down it before the others */
            for (int k = 0; k < g.s3.spr.nv; k++) {
                s3d_vertex *q = &g.s3.spr.v[k];
                float h = q->y;
                q->y = 1.0f + 0.01f * (q->z - (float)sc->camera_y);
                q->z -= h;
            }
        const s3d_flame *f;
        for (int k = 0; p.fx && (f = s3d_flame_at(k)); k++)
            if (g.s3.fx < 1.5f)   /* (2: only the art's out, to see that) */
                s3d_fx_flame(f, f->on * room_at(f->px, f->py), p.stretch);
        s3d_flame own = {.w = 7, .h = 11, .col = {1.0f, 0.62f, 0.26f}, .on = 1, .kind = CT_LAMP_FIRE, .there = 1, .seen = 1};
        for (int k = 0; p.fx && !crystals && g.s3.fx < 1.5f && s3d_torch(k, own.at); k++) {
            own.seed = 0.37f * (float)k, own.px = own.at[0], own.py = own.at[2] - own.at[1], own.ground = 0;
            s3d_fx_flame(&own, room_at(own.px, own.py), p.stretch);
        }
        for (int k = 0; p.fx && g.s3.fx < 1.5f && k < sc->n_lights; k++) {   /* a barrel's, a sconce's */
            const ct_scene_light *q = &sc->light[k];
            int barrel = q->way == CT_LIGHT_BARREL;
            if (!barrel && q->way != CT_LIGHT_SCONCE)
                continue;
            own.px = q->x, own.py = q->y, own.ground = s3d_floor_at(sc, q->x, q->y), own.seed = 0.37f * (float)k;
            own.at[0] = q->x, own.at[1] = own.ground + (barrel ? 13.0f : 27.0f), own.at[2] = (float)q->y + own.ground;
            own.w = barrel ? 10.0f : 6.0f, own.h = barrel ? 15.0f : 10.0f;
            s3d_fx_flame(&own, room_at(own.px, own.py), p.stretch);
        }
        /* its third layer (fog, light, water): its tilemap */
        g.s3.spr_ni = g.s3.spr.ni;
        fog_on = 0;
        if (sc->overlay_w && !sc->sand && !(sc->beams && n_shafts) && sc->layer[2].present && sc->layer[2].tiles &&
            CT_SCENE_STRIDE <= CT_SCENE_WORLD_STRIDE && (sc->vapor == CT_VAPOR_LIGHTS || (!painted_shade(sc) && (!sc->vapor || (falling(sc) && !weather_on()))))) {
            fog_on = 1;
            if (fog_gen != sc->map_generation || fog_id != sc->map_id) {
                fog_gen = sc->map_generation;
                fog_id = sc->map_id;
                bind_tex(0, g.s3.t_overlay);
                p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, CT_SCENE_STRIDE, sc->overlay_h,
                                  GL_RED_INTEGER, GL_UNSIGNED_SHORT, sc->layer[2].tiles);
            }
        }
        p_glBindVertexArray(g.s3.vao[1]);
        s3d_upload(g.s3.vbo[1], g.s3.ebo[1], &g.s3.spr, GL_STREAM_DRAW);
    }
    /* port: asset packs: which of the map's tiles have replacements */
    g.pack3d_on = g.pack_entries > 0 && g.pack_lookup != NULL;
    if (g.pack3d_on) {
        pack_gen++;
        pack_lut_add(&g.s3.map, sc);
        bind_tex(0, g.t_pack_lut);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, PACK_LUT_W, PACK_LUT_H, GL_RED_INTEGER,
                          GL_UNSIGNED_SHORT, pack_lut);
    }
    p_glBindVertexArray(g.vao);
}

/* The map's copies to draw, as offsets (px): one, or for a wrapping world
   map those of its neighbours the view reaches (s3d_world_view). */
static int n_copies = 1;
static float copies[9][2];

/* The left and right side of a place its ground goes on past, map px (-1: it
   doesn't): there the map is drawn again, mirrored. */
static int beyond[2] = {-1, -1};
static int halves[3];   /* (module.h; and how wide the map is) */
static float once_in[4];   /* ct_scene.once */
static int once_to;     /* the rows above this aren't repeated at the sides */
static int again[2][2];   /* past its top and its foot: the map again, so many px up (0: nothing); the edge's row */

static void s3d_draw(int raised_only, int prog)
{
    p_glBindVertexArray(g.s3.vao[0]);
    int first = raised_only ? g.s3.map_ni_floor : 0;
    int world = prog == P3_WSCENE || prog == P3_WSHADOW;
    if (prog == P3_SCENE)
        p_glUniform2f(U(prog, "uJoin"), again[0][0] ? (float)again[0][1] : 0.0f, again[1][0] ? (float)again[1][1] : (float)s3d_foot());
    for (int k = 0; k < (world ? n_copies : 1); k++) {
        if (world)
            p_glUniform3f(U(prog, "uOffset"), copies[k][0], 0.0f, copies[k][1]);
        if (g.s3.map_ni > first)
            p_glDrawElements(GL_TRIANGLES, g.s3.map_ni - first, GL_UNSIGNED_INT,
                             (const void *)(sizeof(uint32_t) * (size_t)first));
    }
    if (world)
        p_glUniform3f(U(prog, "uOffset"), 0.0f, 0.0f, 0.0f);
    for (int k = 0; k < 2 && prog == P3_SCENE && !raised_only; k++) {
        if (beyond[k] < 0 || g.s3.map_ni <= 0)
            continue;
        p_glUniform2f(U(prog, "uMirror"), 1.0f, 2.0f * (float)beyond[k]);
        p_glUniform3f(U(prog, "uHalves"), once_to ? 1e5f : 0.0f, (float)once_to, 0.0f);
        p_glUniform4f(U(prog, "uOnce"), once_in[0], once_in[1], once_in[2], once_in[3]);
        p_glDrawElements(GL_TRIANGLES, g.s3.map_ni, GL_UNSIGNED_INT, NULL);
        p_glUniform3f(U(prog, "uHalves"), 0.0f, 0.0f, 0.0f);
        p_glUniform2f(U(prog, "uMirror"), 0.0f, 0.0f);
    }
    for (int k = 0; k < 2 && prog == P3_SCENE && !raised_only && g.s3.map_ni > 0 && halves[0]; k++) {
        float at = (float)(k ? halves[2] : 0);
        if (beyond[k] >= 0)
            continue;
        p_glUniform3f(U(prog, "uHalves"), (float)halves[0], (float)halves[1], at);
        p_glUniform2f(U(prog, "uMirror"), 1.0f, 2.0f * at);
        p_glDrawElements(GL_TRIANGLES, g.s3.map_ni, GL_UNSIGNED_INT, NULL);
        p_glUniform2f(U(prog, "uMirror"), 0.0f, 0.0f);
        p_glUniform3f(U(prog, "uHalves"), 0.0f, 0.0f, 0.0f);
    }
    for (int j = 0; j < 2 && prog == P3_SCENE && !raised_only && g.s3.map_ni > 0; j++) {
        if (!again[j][0])
            continue;
        p_glUniform2f(U(prog, "uAgain"), (float)again[j][0], (float)again[j][1]);
        for (int k = -1; k < 2; k++) {
            if (k >= 0 && beyond[k] < 0)
                continue;
            p_glUniform2f(U(prog, "uMirror"), k < 0 ? 0.0f : 1.0f, k < 0 ? 0.0f : 2.0f * (float)beyond[k]);
            p_glDrawElements(GL_TRIANGLES, g.s3.map_ni, GL_UNSIGNED_INT, NULL);
        }
        p_glUniform2f(U(prog, "uMirror"), 0.0f, 0.0f);
        p_glUniform2f(U(prog, "uAgain"), 0.0f, 0.0f);
    }
    if (prog == P3_SCENE)
        p_glUniform2f(U(prog, "uJoin"), 0.0f, 0.0f);
    p_glBindVertexArray(g.s3.vao[1]);
    if (g.s3.spr_ni)
        p_glDrawElements(GL_TRIANGLES, g.s3.spr_ni, GL_UNSIGNED_INT, NULL);
    p_glBindVertexArray(g.vao);
}

/* The void about a room, from the map's own color for it: a nearly black one
   loses its tinge (a large red or green dark looks like a fault). */
/* The dark round a place as it is shown: a blow that lifts every color leaves it. */
static uint16_t calm_void(const ct_scene *sc, uint16_t c)
{
    int least = (c & 31) + (c >> 5 & 31) + (c >> 10 & 31);
    uint16_t out = c;
    for (int k = 1; k < 128 && sc->battle; k++) {
        const uint8_t *p = pal_shown + k * 4;
        if (k & 15 && (sc->cgram[k] & 0x7FFF) == (c & 0x7FFF) && (p[0] >> 3) + (p[1] >> 3) + (p[2] >> 3) < least)
            least = (p[0] >> 3) + (p[1] >> 3) + (p[2] >> 3), out = (uint16_t)(p[0] >> 3 | p[1] >> 3 << 5 | p[2] >> 3 << 10);
    }
    return out;
}
static void void_color(uint16_t c, int fight, float out[3])
{
    float top = 0, mean = 0;
    for (int k = 0; k < 3; k++) {
        out[k] = powf((float)(c >> (5 * k) & 31) / 31.0f, 1.1f) * 0.9f;
        top = out[k] > top ? out[k] : top;
        mean += out[k] / 3;
    }
    float keep = 0.12f + 0.88f * clampf((top - 0.10f) / 0.15f, 0, 1);
    float white = clampf((fminf(flash_add[0], fminf(flash_add[1], flash_add[2])) - 0.5f) / 0.4f, 0, 1);   /* (all of it white: so is the void) */
    for (int k = 0; k < 3; k++)
        out[k] = (mean + (out[k] - mean) * keep) * flash_keep[k] + (fight ? 0.92f * white : 0.5f + 0.42f * white) * flash_add[k];   /* (in a fight the dark stays dark) */
}

#include "hd2d_sunlight.h"
#include "subtitle.h"

/* How much its floors are of hewn stone: 1 halls and dungeons, less where
   they are of metal or boards. */
static float stony(const ct_scene *sc)
{
    if (sc->mode != CT_SCENE_FIELD || sc->sky || sc->lava)
        return 0;
    return sc->mood == CT_MOOD_STONE || sc->mood == CT_MOOD_GLOOM || sc->mood == CT_MOOD_HOT ? 1.0f : sc->mood == CT_MOOD_MACHINE ? 0.6f : sc->mood == CT_MOOD_HOME ? 0.3f : 0.0f;
}
static void s3d_light_uniforms(int P, const ct_scene *sc, int world, float a)
{
    accent_uniforms(P, sc, world, a);
    /* the eight windows nearest to the middle of the view */
    int n = 0, at[8];
    float far_[8], mid[2] = {(float)sc->camera_x + 128.0f, (float)sc->camera_y + 112.0f};
    if (g.s3.look[0] != 0 || g.s3.look[1] != 0)
        memcpy(mid, g.s3.look, sizeof mid);
    for (int k = 0; k < n_beams && !world && g.s3.rays > 0 && a > 0.5f; k++) {
        float dx = 0.5f * (beams[k][0] + beams[k][1]) - mid[0], dz = beams[k][4] - mid[1];
        float d = dx * dx + dz * dz;
        if (d > 420.0f * 420.0f || room_at(0.5f * (beams[k][0] + beams[k][1]), beams[k][4] - 1.0f) < 0.5f || (n == 8 && d >= far_[7]))
            continue;
        int j = n < 8 ? n++ : 7;
        for (; j > 0 && far_[j - 1] > d; j--) {
            far_[j] = far_[j - 1];
            at[j] = at[j - 1];
        }
        far_[j] = d;
        at[j] = k;
    }
    p_glUniform2f(U(P, "uOver"), sc->afar && !world ? gone_by[0] : 0.0f, sc->afar && !world ? gone_by[1] : 0.0f);
    p_glUniform4f(U(P, "uSky"), !world && sc->afar ? 0.62f * g.s3.clouds : !world && sc->sky ? (s3d_air_now() == AIR_CLOUDS ? 0.80f : 0.30f) * a * g.s3.clouds : 0.0f,
                  (float)(g.frame % 360000u) / 60.0f, !world && no_water ? 0.0f : a * g.s3.water, a * g.s3.lava);
    /* (molten ground goes on past a place's edges: emit_beyond) */
    int shut = !world && !sc->vista && !sc->lava && sc->area[2] > 0 && g.s3.look[0] == 0 && g.s3.look[1] == 0;
    p_glUniform4f(U(P, "uArea"), sc->area[0], sc->area[1], shut ? sc->area[2] : !world && sc->lava && sc->view_to > 0 && g.s3.look[0] == 0 && g.s3.look[1] == 0 ? -1.0f : 0.0f, sc->lava && sc->view_to > 0 ? sc->view_to : place_ends > 0 && place_ends < sc->area[3] ? place_ends : sc->area[3]);
    float fire[4] = {0};
    fire[3] = world && g.s3.fx > 0 ? s3d_pits_fire(fire) * g.s3.lamps : 0;
    p_glUniform4f(U(P, "uFire"), fire[0], fire[1], fire[2], fire[3]);
    p_glUniform1f(U(P, "uStage"), sc->front == 1 ? 1.0f : 0.0f);
    p_glUniform2f(U(P, "uSides"), (float)beyond[0], (float)beyond[1]);
    once_to = world ? 0 : sc->once_to;
    for (int k = 0; k < 4; k++)
        once_in[k] = world ? 0.0f : (float)sc->once[k];
    p_glUniform1f(U(P, "uSolo"), sc->front_once ? 1.0f : 0.0f);
    p_glUniform1f(U(P, "uLava"), sc->lava ? clampf(a * g.s3.lava, 0, 1) : 0.0f);
    p_glUniform1i(U(P, "uWins"), n);
    for (int k = 0; k < n; k++) {
        static const char *const w[8] = {"uWin[0]", "uWin[1]", "uWin[2]", "uWin[3]",
                                         "uWin[4]", "uWin[5]", "uWin[6]", "uWin[7]"};
        static const char *const z[8] = {"uWinZ[0]", "uWinZ[1]", "uWinZ[2]", "uWinZ[3]",
                                         "uWinZ[4]", "uWinZ[5]", "uWinZ[6]", "uWinZ[7]"};
        const float *b = beams[at[k]];
        p_glUniform4f(U(P, w[k]), b[0], b[1], b[2], b[3]);
        p_glUniform1f(U(P, z[k]), b[4]);
    }
    p_glUniform3f(U(P, "uBeam"), 0.3f, -0.8f, 0.75f);
    p_glUniform3f(U(P, "uBeamCol"), 1.0f - 0.72f * night_now, 0.84f - 0.48f * night_now - 0.10f * dusk_now, 0.55f + 0.03f * night_now - 0.20f * dusk_now);
    p_glUniform4f(U(P, "uPuddle"), !world && sc->sky && open_air(sc) ? soaked * a : 0.0f, rain_amt, !world && sc->mood == CT_MOOD_NIGHT ? a : 0.0f, world ? 0.0f : night_now * a);
    p_glUniform1i(U(P, "uTop"), 8);
    bind_tex(8, t_top ? t_top : g.t_mat);
    p_glUniform1i(U(P, "uRooms"), 4);
    bind_tex(4, room_tex ? room_tex : g.t_mat);
    if (!world) {
        p_glUniform1f(U(P, "uEven"), n_seams ? 1.0f : 0.0f);
        p_glUniform1i(U(P, "uSeams"), 6);
        bind_tex(6, seam_tex ? seam_tex : g.t_mat);
    }
    p_glUniform1i(U(P, "uMath"), 9);
    bind_tex(9, math_tex ? math_tex : g.t_mat);
    p_glUniform1f(U(P, "uMathAmt"), math_tex && math_on ? 1.0f : 0.0f);
    p_glUniform1f(U(P, "uMathFoot"), math_foot);
    p_glUniform4f(U(P, "uKeep"), flash_keep[0], flash_keep[1], flash_keep[2], flash_keep[3]);
    p_glUniform1f(U(P, "uFight"), sc->battle ? sheet_on ? 2.0f : 1.0f : 0.0f);
    p_glUniform1f(U(P, "uSwapped"), !sc->battle ? sc->painted_foe ? 2.0f : 0.0f : sc->painted_foe ? sc->sets_swapped ? 3.0f : 2.0f : sc->sets_swapped ? 1.0f : 0.0f);
    int lit = world ? 0 : n_lit;
    p_glUniform1i(U(P, "uLamps"), lit);
    unsigned sky[4] = {0, 0, 0, 0};
    for (int k = 0; k < 8 && g.s3.clouds > 0 && sc->sky_art; k++)
        sky[k >> 1] |= (unsigned)sc->sky_ink[k] << (16 * (k & 1));
    p_glUniform4ui(U(P, "uSkyArt"), sky[0], sky[1], sky[2], sky[3]);
    p_glUniform1i(U(P, "uSkyGap"), world ? (int)sc->layer[1].chr_base : -1);
    {       /* (beside a spell that burns the day is dimmer, and its light falls the harder) */
        static float dusk;
        static unsigned at;
        float pow_ = !world && sc->battle && g.s3.fx > 0 ? fminf(fmaxf(spell_lit, 0.42f * s3d_spell_dark()), 1.3f) : 0;
        if (at != g.frame)
            dusk = g.frame - at > 30 ? 0 : dusk + clampf(pow_ - dusk, -0.035f, 0.10f), at = g.frame;
        p_glUniform3f(U(P, "uRoom"), world ? 0.0f : fminf(0.72f, (0.05f + 0.34f * (art_lift - 0.5f) + mood_now.dim + (float)sc->dim / 255.0f) * lamp_amt * a + 0.36f * dusk * a),
                      world ? 1.0f : 1.0f + (art_lift - 1.0f) * a, world ? 0.0f : fmaxf(lamp_amt, 0.9f * fminf(1, 2 * dusk)) * a);
    }
    uint16_t vc = 0;
    int around = !world && s3d_around_color(sc, &vc);
    {       /* (as the palette has it now: it is eased) */
        float v[3] = {(float)(vc & 31) / 31.0f, (float)(vc >> 5 & 31) / 31.0f, (float)(vc >> 10 & 31) / 31.0f};
        for (int k = 1; k < 128 && around; k++)
            if (k & 15 && (sc->cgram[k] & 0x7FFF) == (vc & 0x7FFF)) {
                for (int i = 0; i < 3; i++)
                    v[i] = (float)pal_shown[k * 4 + i] / 255.0f;
                break;
            }
        p_glUniform3f(U(P, "uVoid"), v[0], v[1], v[2]);
    }
    float vf[3];
    void_color(calm_void(sc, vc), sc->battle, vf);
    {   /* leaves that are black but for a lit rim: the wood has a color of its own */
        float wood[4] = {0, 0, 0, world ? 0 : clampf((0.62f - s3d_wood_light()) / 0.16f, 0, 1)}, leaf[3];
        if (wood[3] > 0 && s3d_leaf_color(sc, leaf)) {
            float m = 0.3f * leaf[0] + 0.55f * leaf[1] + 0.15f * leaf[2] + 0.02f;
            for (int i = 0; i < 3; i++)
                wood[i] = 0.14f * (0.25f * leaf[i] / m + 0.75f * (const float[3]){0.30f, 1.05f, 1.45f}[i]);
        } else
            wood[3] = 0;
        p_glUniform4f(U(P, "uWood"), wood[0], wood[1], wood[2], wood[3]);
    }
    p_glUniform4f(U(P, "uAround"), vf[0], vf[1], vf[2],
                  around ? n_rooms ? 1.0f : 0.5f : 0.0f);
    p_glUniform3f(U(P, "uTint"), (1.0f + (mood_now.tint[0] - 1.0f) * a) * (1 + 0.35f * alarm_), (1.0f + (mood_now.tint[1] - 1.0f) * a) * (1 - 0.68f * alarm_),
                  (1.0f + (mood_now.tint[2] - 1.0f) * a) * (1 - 0.72f * alarm_));
    if (!world && sc->sewer)   /* (little light comes down here, and that is foul) */
        p_glUniform3f(U(P, "uTint"), 1 - 0.20f * a, 1 - 0.15f * a, 1 - 0.24f * a);
    float time = (float)(g.frame % 360000u) / 60.0f;
    p_glUniform4f(U(P, "uWindow"), !world && g.s3.lamps > 0 ? (float)sc->window[0] : 0.0f, sc->window[1], sc->window[2], sc->window[3]);
    {
        int nm, n_ = 0;
        const s3d_mark *m = s3d_spell_marks(&nm);
        float at_[6][4], how[6][4];
        for (int k = 0; k < nm && n_ < 6 && !world; k++)
            if (m[k].amt > 0.01f) {
                float p_[4] = {m[k].x, m[k].y, m[k].z, m[k].r}, h_[4] = {(float)m[k].is, m[k].amt, m[k].seed, time};
                memcpy(at_[n_], p_, sizeof p_), memcpy(how[n_++], h_, sizeof h_);
            }
        p_glUniform1i(U(P, "uMarks"), n_);
        if (n_)
            p_glUniform4fv(U(P, "uMark"), n_, at_[0]), p_glUniform4fv(U(P, "uMarkHow"), n_, how[0]);
    }
    p_glUniform1f(U(P, "uSun"), s3d_stage_sun(time));
    p_glUniform4f(U(P, "uYard"), !world && sc->vista ? (float)sc->vista->mid : 0.0f, !world && sc->vista ? (float)sc->vista->foot : 0.0f, !world && sc->vista ? a : 0.0f, (float)(g.frame % 360000u) / 60.0f);
    p_glUniform4f(U(P, "uStone"), world ? 0.0f : stony(sc), world || masonry[3] <= 0 ? 0.0f : 1.0f, sc->mood == CT_MOOD_HOT ? 1.0f : 0.0f, masonry[3]);
    p_glUniform4f(U(P, "uRock"), world ? 0.0f : (float)sc->rocky / 255.0f * a, sc->mood == CT_MOOD_CAVE ? 1.0f : 0.0f, sc->sky ? 1.0f : 0.0f, s3d_warm_water() > 0.25f ? 1.0f : 0.0f);
    /* A cave's edges are cut out as they are painted; not where a glowing
       shape as large as the screen is drawn over it all: it would shine on
       the ground below, too. */
    p_glUniform1f(U(P, "uRagged"), !world && sc->rocky && sc->mood == CT_MOOD_CAVE && masonry[3] > 0 &&
                  !(sc->layer[2].present && sc->overlay_w == 32 && sc->overlay_h == 32) ? 1.0f : 0.0f);
    static float lo_, hi_;
    static uint32_t h_map = ~0u, h_gen;
    if (!world && sc->rocky && (h_map != sc->map_id || h_gen != sc->map_generation))
        s3d_heights(sc, &lo_, &hi_), h_map = sc->map_id, h_gen = sc->map_generation;
    p_glUniform2f(U(P, "uDeep"), lo_, hi_);
    static const float moss[3][3] = {{0.10f, 0.62f, 0.80f}, {0.16f, 0.40f, 0.95f}, {0.10f, 0.75f, 0.55f}};
    const float *mo = moss[sc->map_id % 3];
    p_glUniform3f(U(P, "uMoss"), mo[0], mo[1], mo[2]);
    p_glUniform4f(U(P, "uSand"), sand_ink[0], sand_ink[1], sand_ink[2], !world && sc->sand && masonry[3] > 0 ? masonry[3] * a : 0.0f);
    p_glUniform1i(U(P, "uSinks"), world ? 0 : n_sink);
    if (n_sink && !world)
        p_glUniform3fv(U(P, "uSink"), n_sink, sink_at[0]);
    p_glUniform2f(U(P, "uMapSize"), 16.0f * (float)sc->map_w, 16.0f * (float)sc->map_h);
    float we[8][3] = {{0}}, wh[8][3] = {{0}};   /* the nearest of the worn places */
    int nw = 0;
    for (int k = 0; !world && (stony(sc) >= 1 || crystals) && k < n_wear && nw < 8; k++) {
        const float *q = wear_at[k];
        int set = g.s3.look[0] != 0 || g.s3.look[1] != 0;
        float mx = set ? g.s3.look[0] : (float)sc->camera_x + 128, my = set ? g.s3.look[1] : (float)sc->camera_y + 112;
        if (fabsf(q[0] - mx) > 250 + q[2] || fabsf(q[1] - my) > 190 + q[2])
            continue;
        memcpy(we[nw], q, sizeof we[nw]);
        wh[nw][0] = q[3], wh[nw++][1] = q[4];
    }
    p_glUniform1i(U(P, "uWorn"), nw);
    if (nw) {
        p_glUniform3fv(U(P, "uWear"), nw, we[0]);
        p_glUniform3fv(U(P, "uWearHow"), nw, wh[0]);
    }
    p_glUniform1f(U(P, "uPanels"), world ? 0.0f : (float)sc->panels / 255.0f * a);
    p_glUniform2f(U(P, "uMetal"), world ? 0.0f : (float)sc->metal / 255.0f * a, (float)sc->rust / 255.0f);
    p_glUniform3f(U(P, "uMasonry"), masonry[0], masonry[1], masonry[2]);
    p_glUniform3f(U(P, "uHaze"), mood_now.haze[0], mood_now.haze[1], mood_now.haze[2]);
    p_glUniform1f(U(P, "uWarm"), world ? 0.0f : 0.5f * mood_now.fire);
    if (lit) {
        p_glUniform3fv(U(P, "uLampPos"), lit, lamp_pos[0]);
        p_glUniform3fv(U(P, "uLampCol"), lit, lamp_col[0]);
        p_glUniform3fv(U(P, "uLampEtc"), lit, lamp_etc[0]);
        p_glUniform3fv(U(P, "uLampDir"), lit, lamp_dir[0]);
    }
    p_glUniform1f(U(P, "uFigures"), figure_light);
    p_glUniform1f(U(P, "uLowSun"), low_sun && !world ? 1.0f : 0.0f);
    p_glUniform1f(U(P, "uAwake"), s3d_awake());
    float under_[3] = {0};   /* (the fire it flies over) */
    if (!craft_on || world || !sc->back_tiles || clouds_below(sc, under_) || under_[0] < 1.6f * under_[2])
        memset(under_, 0, sizeof under_);
    p_glUniform4f(U(P, "uCraft"), craft_on && !world ? (sc->afar || sc->cabin ? 1.0f : 0.56f) : 0.0f, under_[0] > 0 ? 1.0f : 0.0f, fmaxf(under_[1], 0.45f), 0.35f * under_[2]);
    p_glUniform4f(U(P, "uStrike"), strike_[0], strike_[1], strike_[2], strike_[3]);
    p_glUniform1i(U(P, "uFeet"), world || try_ground <= 0 ? 0 : n_feet_);
    if (n_feet_ && !world) {
        p_glUniform4fv(U(P, "uFoot"), n_feet_, feet[0]);
        for (int k = 0; k < n_feet_; k++) {
            static const char *const name[16] = {"uFootWho[0]", "uFootWho[1]", "uFootWho[2]", "uFootWho[3]", "uFootWho[4]", "uFootWho[5]", "uFootWho[6]", "uFootWho[7]", "uFootWho[8]", "uFootWho[9]", "uFootWho[10]", "uFootWho[11]", "uFootWho[12]", "uFootWho[13]", "uFootWho[14]", "uFootWho[15]"};
            p_glUniform1i(U(P, name[k]), feet_who[k]);
        }
        p_glUniform4fv(U(P, "uUnder"), n_feet_, under[0]);
    }
    p_glUniform1f(U(P, "uDepths"), !world && sc->shaft ? 1.0f : 0.0f);
    p_glUniform1f(U(P, "uSewer"), !world && sc->sewer ? 1.0f : 0.0f);
    if (!world && sc->sewer) {
        float ring[20][4], wake[5][4], spill[10][4];
        int n_wake, n_ring = s3d_sewer_stir(ring, 20, wake, &n_wake), n_spill = s3d_sewer_spills(spill, 10);
        p_glUniform3i(U(P, "uStir"), n_ring, n_wake, n_spill);
        if (n_ring)
            p_glUniform4fv(U(P, "uRing"), n_ring, ring[0]);
        if (n_wake)
            p_glUniform4fv(U(P, "uWake"), n_wake, wake[0]);
        if (n_spill)
            p_glUniform4fv(U(P, "uSpill"), n_spill, spill[0]);
    }
    p_glUniform1i(U(P, "uStands"), world ? 0 : n_who);
    if (n_who && !world) {
        p_glUniform3fv(U(P, "uStand"), n_who, who[0]);
        p_glUniform3fv(U(P, "uStandSize"), n_who, who_size[0]);
    }
}

static s3d_view s3d_make_view(const float *eye, const float *at, const float *up, float fovy,
                              float dist, int pw, int ph)
{
    s3d_view v = {.focal = 0.5f * (float)ph / tanf(fovy * 0.5f), .near = dist * 0.15f,
                  .w = pw, .h = ph,   /* (pw x ph: the render size) */
                  .ui_x = ui_x * pw / g.pic_w, .ui_w = ui_w * pw / g.pic_w};
    for (int k = 0; k < 3; k++) {
        v.eye[k] = eye[k];
        v.at[k] = at[k];
        v.fwd[k] = at[k] - eye[k];
    }
    v3_norm(v.fwd);   /* as m4_look */
    float *f = v.fwd, *r = v.right, *u = v.up;
    r[0] = f[1] * up[2] - f[2] * up[1];
    r[1] = f[2] * up[0] - f[0] * up[2];
    r[2] = f[0] * up[1] - f[1] * up[0];
    v3_norm(r);
    u[0] = r[1] * f[2] - r[2] * f[1];
    u[1] = r[2] * f[0] - r[0] * f[2];
    u[2] = r[0] * f[1] - r[1] * f[0];

    /* What the view sees of the ground (y = -10), a margin for the
       mountains, and the far plane where a ray misses it. */
    return v;
}

/* The world map's camera-dependent part: the sprites (snapped to the
   target's pixels, so they need the camera), the overlay plane, and which
   copies of the wrapping map the view reaches. */
#ifndef GL_ONE_MINUS_SRC_COLOR
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#endif
#define S3D_CLOUD_Y 110.0f
static void s3d_world_view(const ct_scene *sc, const float *eye, const float *at,
                           const float *up, float fovy, float dist, int pw, int ph)
{
    s3d_view v = s3d_make_view(eye, at, up, fovy, dist, pw, ph);
    const float *f = v.fwd, *r = v.right, *u = v.up;
    float th = tanf(fovy * 0.5f), tw = th * (float)pw / (float)ph, far_ = dist * 5.0f;
    float x0 = eye[0], x1 = eye[0], z0 = eye[2], z1 = eye[2];
    for (int k = 0; k < 4; k++) {
        float sx = k & 1 ? 1.0f : -1.0f, sy = k & 2 ? 1.0f : -1.0f, d[3];
        for (int j = 0; j < 3; j++)
            d[j] = f[j] + r[j] * sx * tw + u[j] * sy * th;
        for (int pl = 0; pl < 2; pl++) {   /* the ground, and the overlay plane above it */
            float y = pl ? S3D_CLOUD_Y : -10.0f;
            float t = d[1] < -1e-3f ? (eye[1] - y) / -d[1] : far_;
            t = t > far_ ? far_ : t;
            float px = eye[0] + d[0] * t, pz = eye[2] + d[2] * t;
            x0 = px < x0 ? px : x0;
            x1 = px > x1 ? px : x1;
            z0 = pz < z0 ? pz : z0;
            z1 = pz > z1 ? pz : z1;
        }
    }
    x0 -= 64;
    x1 += 64;
    z0 -= 64;
    z1 += 64;
    float mw = (float)sc->map_w * sc->cell_px, mh = (float)sc->map_h * sc->cell_px;
    n_copies = 0;
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            if (!sc->wrap && (i || j))
                continue;
            float ox = (float)i * mw, oz = (float)j * mh;
            if (ox + mw < x0 || ox > x1 || oz + mh < z0 || oz > z1)
                continue;
            copies[n_copies][0] = ox;
            copies[n_copies][1] = oz;
            n_copies++;
        }

    s3d_build_world_sprites(sc, &v, g.s3.marks, &g.s3.spr);
    g.s3.spr_ni = g.s3.spr.ni;
    cloud_first = g.s3.spr.ni;
    cloud_ni = 0;
    if (sc->overlay_blend && sc->layer[2].present && sc->overlay_w && sc->overlay_h) {
        float c[4][3] = {{x0, S3D_CLOUD_Y, z0}, {x1, S3D_CLOUD_Y, z0}, {x0, S3D_CLOUD_Y, z1},
                         {x1, S3D_CLOUD_Y, z1}};
        if (user_weather <= 0 && !s3d_emit_corners(&g.s3.spr, c, 0, 0, 0))   /* (as a flat one: sky.frag has them else) */
            cloud_ni = 6;
    }
    p_glBindVertexArray(g.s3.vao[1]);
    s3d_upload(g.s3.vbo[1], g.s3.ebo[1], &g.s3.spr, GL_STREAM_DRAW);
    p_glBindVertexArray(g.vao);
}


/* ssao.frag's kernel of n samples (at most 16), x y z each, in units of
   its radius: a golden-angle spiral over the unit disc lifted to the
   hemisphere (cosine-weighted, z along the normal), the samples' reach
   growing from a fifth of the radius to all of it. */
static void s3d_ao_kernel(float *k, int n)
{
    for (int i = 0; i < n; i++) {
        float q = (i + 0.5f) / (float)n, phi = (float)i * 2.3999632f, r = sqrtf(q);
        float len = 0.2f + 0.8f * q * q;
        k[i * 3 + 0] = cosf(phi) * r * len;
        k[i * 3 + 1] = sinf(phi) * r * len;
        k[i * 3 + 2] = sqrtf(1.0f - q) * len;
    }
}

/* The 3D view into g.s3's targets: the surfaces at the render scale,
   their ambient occlusion, EASU up to the picture size when the render
   scale is below 1, the UI on top at the picture size. post() reads the
   result (bind_picture). */
/* Console pixels the 3D scene doesn't hold: the scene's BG1 is the map as
   the game keeps it, but the console's BG1 can show more, drawn into its
   tilemap only (a text box's window, under its BG3 text). Per 8x8 tile of
   BG1 on the screen (the scene's camera is BG1's scroll), the console's
   BG1 pixels there are compared with the scene's tile decoded from VRAM
   and CGRAM; a tile where they mostly differ is marked, and where marked
   tiles make a box, every console pixel in it is laid flat over the 3D
   picture, as the UI is. */
static int box_set;   /* g.s3.t_box holds marks (the 2D path sets them too) */
static void s3d_box_mask(const ct_scene *sc, const uint8_t *bgrx, const uint8_t *layers,
                         int ui_z)
{
    static uint8_t mask[SCHED_WIDTH * SCHED_HEIGHT];
    memset(mask, 0, sizeof mask);
    int any = 0;
    uint8_t mk[29][33];   /* marked tiles, from the camera's top-left one */
    memset(mk, 0, sizeof mk);
    const ct_scene_layer *L = &sc->layer[0];
    /* (No UI text on screen: no box to find, so skip the per-pixel scan.) */
    if (ui_z >= 0 && sc->mode == CT_SCENE_FIELD && L->present && L->tiles && sc->vram &&
        sc->cgram && sc->brightness >= 4) {
        uint8_t lev[32];
        for (int c = 0; c < 32; c++) {
            int v = c * sc->brightness / 15;
            lev[c] = (uint8_t)(v << 3 | v >> 2);
        }
        int tw = 2 * sc->map_w, th = 2 * sc->map_h, cx = sc->camera_x, cy = sc->camera_y;
        int foot = SCHED_HEIGHT;   /* (the last rows may be kept black: no box) */
        for (int dark = 1; dark && foot > 190; foot -= dark)
            for (int x = 0; x < SCHED_WIDTH && dark; x++) {
                const uint8_t *p = &bgrx[((foot - 1) * SCHED_WIDTH + x) * 4];
                dark = !(p[0] | p[1] | p[2] | layers[(foot - 1) * SCHED_WIDTH + x]);
            }
        foot -= foot < SCHED_HEIGHT ? 4 : 0;
        for (int ty = cy >> 3; ty * 8 - cy < SCHED_HEIGHT; ty++)
            for (int tx = cx >> 3; tx * 8 - cx < SCHED_WIDTH; tx++) {
                /* (the console's map goes on past its edge with its other side) */
                uint16_t e = tw > 0 && th > 0 ? L->tiles[((ty % th + th) % th) * CT_SCENE_STRIDE + (tx % tw + tw) % tw] : 0;
                uint32_t a = (L->chr_base + (e & 0x3FFu) * 16u) & 0x7FFFu;
                int seen = 0, diff = 0;
                for (int v = 0; v < 8; v++) {
                    int y = ty * 8 - cy + v;
                    if (y < 0 || y >= foot)
                        continue;
                    int r = e & 0x8000 ? 7 - v : v;
                    uint16_t w0 = sc->vram[(a + (uint32_t)r) & 0x7FFF],
                             w1 = sc->vram[(a + 8u + (uint32_t)r) & 0x7FFF];
                    for (int u = 0; u < 8; u++) {
                        int x = tx * 8 - cx + u, k = y * SCHED_WIDTH + x;
                        if (x < 0 || x >= SCHED_WIDTH || (layers[k] & 7) != 0)
                            continue;   /* not BG1 there */
                        int sh = e & 0x4000 ? u : 7 - u;
                        int ci = (w0 >> sh & 1) | (w0 >> (sh + 8) & 1) << 1 |
                                 (w1 >> sh & 1) << 2 | (w1 >> (sh + 8) & 1) << 3;
                        seen++;
                        if (!ci) {
                            diff++;
                            continue;
                        }
                        uint16_t c = sc->cgram[(L->pal_base + ((e >> 10) & 7) * 16 + ci) & 255];
                        const uint8_t *p = &bgrx[k * 4];
                        diff += abs(p[2] - lev[c & 31]) > 8 || abs(p[1] - lev[c >> 5 & 31]) > 8 ||
                                abs(p[0] - lev[c >> 10 & 31]) > 8;
                    }
                }
                if ((ty + 1) * 8 - cy > foot || diff < 6 || diff * 2 < seen)
                    continue;
                mk[ty - (cy >> 3)][tx - (cx >> 3)] = 1;
            }
        /* A box is a band of tiles across the screen with the UI's text
           in it: runs of at least 16 marked tiles in a row, within 10
           tile rows of a row with UI pixels (scattered marks are tiles
           the game changed, or color math; a band far from any text is
           the void below a map, which the console fills and the scene
           doesn't). */
        int text_row[29] = {0};
        for (int y = 0; ui_z >= 0 && y < SCHED_HEIGHT; y++) {
            const uint8_t *row = layers + y * SCHED_WIDTH;
            int n = 0;
            for (int x = 0; x < SCHED_WIDTH; x++)
                n += (row[x] >> 4) == ui_z && (row[x] & 7) < 4 &&
                     !(boxes && boxes[y * SCHED_WIDTH + x] > 1);
            if (n >= 4)
                text_row[(y + (cy & 7)) >> 3] = 1;
        }
        for (int r = 0; r < 29; r++) {
            int near = 0;
            for (int t = r - 10; t <= r + 10 && !near; t++)
                near = t >= 0 && t < 29 && text_row[t];
            for (int c0 = 0; near && c0 < 33;) {
                int c1 = c0;
                while (c1 < 33 && mk[r][c1])
                    c1++;
                for (int c = c0; c1 - c0 >= 16 && c < c1; c++) {
                    any = 1;
                    for (int v = 0; v < 8; v++)
                        for (int u = 0; u < 8; u++) {
                            int x = ((cx >> 3) + c) * 8 - cx + u, y = ((cy >> 3) + r) * 8 - cy + v;
                            if (x >= 0 && x < SCHED_WIDTH && y >= 0 && y < SCHED_HEIGHT)
                                mask[y * SCHED_WIDTH + x] = 1;
                        }
                }
                c0 = c1 > c0 ? c1 : c0 + 1;
            }
        }
    }
    for (int k = 0; boxes && k < SCHED_WIDTH * SCHED_HEIGHT; k++)
        any |= mask[k] |= boxes[k];
    if (any || box_set) {
        bind_tex(0, g.s3.t_box);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCHED_WIDTH, SCHED_HEIGHT, GL_RED_INTEGER,
                          GL_UNSIGNED_BYTE, mask);
    }
    box_set = any;
}

/* Where a molten floor lies bare (and past the map's sides, where it goes
   on), in the water map's blue, for the light that comes up from it. */
static const uint8_t *lava_map(const ct_scene *sc)
{
    enum { W = 8 * CT_SCENE_STRIDE };
    static uint8_t px[W][W][4];
    const ct_scene_layer *F = &sc->layer[0], *B = &sc->layer[1];
    for (int ty = 0; ty < CT_SCENE_STRIDE; ty++)
        for (int tx = 0; tx < CT_SCENE_STRIDE; tx++) {
            int in = tx < 2 * sc->map_w && ty < 2 * sc->map_h, at = ty * CT_SCENE_STRIDE + tx;
            uint16_t f = in && F->present ? F->tiles[at] : 0;
            uint32_t a = (F->chr_base + (f & 0x3FFu) * 16u) & 0x7FFFu;
            for (int v = 0; v < 8; v++)
                for (int u = 0; u < 8; u++) {
                    uint8_t *p = px[8 * ty + v][8 * tx + u];
                    int r = f & 0x8000 ? 7 - v : v, sh = f & 0x4000 ? u : 7 - u;
                    int over = in && F->present && (((sc->vram[(a + (uint32_t)r) & 0x7FFF] | sc->vram[(a + 8u + (uint32_t)r) & 0x7FFF]) * 0x101u >> sh & 0x101) ||
                                (sc->vram[(a + (uint32_t)r) & 0x7FFF] >> (sh + 8) & 1) || (sc->vram[(a + 8u + (uint32_t)r) & 0x7FFF] >> (sh + 8) & 1));
                    p[0] = p[1] = 128;
                    p[2] = !in || (B->present && (B->tiles[at] >> 10 & 7) == 3 && !over) ? 255 : 0;
                    p[3] = 255;
                }
        }
    return &px[0][0][0];
}

/* A light's view of what is about `at`, from direction L (to the light). */
static void shadow_matrix(float out[16], const float L[3], const float at[3], float R, float far_)
{
    float from[3] = {at[0] + L[0] * far_ * 0.5f, at[1] + L[1] * far_ * 0.5f, at[2] + L[2] * far_ * 0.5f - 60.0f};
    float to[3] = {at[0], at[1], at[2] - 60.0f}, up[3] = {0.0f, 0.0f, -1.0f}, view[16], proj[16];
    m4_look(view, from, to, up);
    m4_ortho(proj, R, R, 1.0f, far_);
    m4_mul(out, proj, view);
}
/* What stands up, into the shadow map. */
static void shadow_draw(int PS, const float lmvp[16])
{
    p_glUseProgram(g.prog[PS]);
    p_glUniformMatrix4fv(U(PS, "uMVP"), 1, GL_FALSE, lmvp);
    p_glUniformMatrix4fv(U(PS, "uLightMVP"), 1, GL_FALSE, lmvp);
    p_glUniform1i(U(PS, "uVram"), 0);
    bind_tex(0, g.s3.t_vram);
    p_glBindFramebuffer(GL_FRAMEBUFFER, g.s3.fbo_shadow);
    p_glViewport(0, 0, S3D_SHADOW_SIZE, S3D_SHADOW_SIZE);
    p_glClear(GL_DEPTH_BUFFER_BIT);
    p_glEnable(GL_POLYGON_OFFSET_FILL);
    p_glPolygonOffset(1.5f, 2.0f);
    bind_tex(11, g.t_pack_rects);   /* port: asset packs (whole pictures) */
    p_glActiveTexture(GL_TEXTURE0 + 12);
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, g.t_pack_atlas);
    p_glUniform1f(U(PS, "uLeafy"), s3d_in_wood() ? 1.0f : 0.0f);
    s3d_draw(1, PS);
    if (g.m_ni) {   /* port: asset packs' models */
        p_glUseProgram(g.prog[P3_MSHADOW]);
        p_glUniformMatrix4fv(U(P3_MSHADOW, "uMVP"), 1, GL_FALSE, lmvp);
        p_glUniformMatrix4fv(U(P3_MSHADOW, "uLightMVP"), 1, GL_FALSE, lmvp);
        models_draw(P3_MSHADOW, (const float (*)[2])copies, n_copies);
    }
    p_glDisable(GL_POLYGON_OFFSET_FILL);
}

/* A place that can be seen whole, its walls as high as they are, with the camera
   dist / near_ to dist / far_ away: which, and where it stands then. 0: too large. */
static float whole_place(const int box[4], float tilt, float fovy, float aspect, float dist, float near_, float far_, float at[2])
{
    enum { N = 640 };
    static float high[N];
    const s3d_mesh *m = &g.s3.map;
    const float t = tanf(fovy * 0.5f), st = sinf(tilt), ct = cosf(tilt), edge = 0.88f;
    float cx = 0.5f * (float)(box[0] + box[2]), half = 0.5f * (float)(box[2] - box[0]) + 4, z1 = (float)box[3];
    int first = N, last = -1;
    for (int i = 0; i < N; i++)
        high[i] = -1;
    for (int i = 0; i < m->nv; i++) {
        const s3d_vertex *v = &m->v[i];
        float row = v->z - v->y;
        int b = (int)(v->z - (float)box[1] + 16) / 4;
        if (v->y < -0.5f || v->x < (float)box[0] - 1 || v->x > (float)box[2] + 1 || row < (float)box[1] - 1 || row > z1 + 1 || b < 0 || b >= N)
            continue;
        high[b] = v->y > high[b] ? v->y : high[b];
        first = b < first ? b : first, last = b > last ? b : last;
    }
    if (last < first)
        return 0;
    if (g.s3.camlog)
        for (int b = first; b <= last; b++)
            fprintf(stderr, "cam high z %d: %.0f\n", 4 * b - 16 + box[1], (double)high[b]);
    for (float f = near_; f >= far_; f -= 0.01f) {
        float d = dist / f, low = z1 - edge * t * d / (ct + edge * t * st), z = low;
        for (; z < low + 200; z += 2) {
            int ok = 1;
            for (int b = first; b <= last && ok; b++) {
                if (high[b] < 0)
                    continue;
                float dz = (float)(4 * b - 16 + box[1]) - z, deep = d - high[b] * ct - dz * st;
                ok = (high[b] * st - dz * ct) <= edge * t * deep && half <= 0.97f * t * aspect * deep;
            }
            if (!ok)
                break;
        }
        if (z > low) {
            at[0] = cx, at[1] = 0.5f * (low + z - 2);
            return f;
        }
    }
    return 0;
}

/* The console's view, steadied: a px or two to and fro (someone running
   against a wall, a step taken in place) moves nothing, and a walk sets it
   going and stops it softly. A tremble of its own, with the leader standing
   still, is the game's (the ground shakes): that stays. */
static void steady_view(const ct_scene *sc, float out[2])
{
    static float at[2], mean[2];
    static int32_t was[2], stood[2];
    static uint32_t map = ~0u;
    static int way[2], since[2], still, quake;
    const int32_t cam[2] = {sc->camera_x, sc->camera_y};
    int lead = sc->player < sc->n_objects ? sc->player : -1;
    if (map != sc->map_id || abs(cam[0] - was[0]) > 32 || abs(cam[1] - was[1]) > 32 || sc->front) {
        for (int k = 0; k < 2; k++)
            at[k] = mean[k] = (float)cam[k], way[k] = 0, since[k] = 99;
        still = quake = 0;
    }
    if (lead >= 0 && (sc->object[lead].x != stood[0] || sc->object[lead].y != stood[1]))
        still = 0;
    else
        still += still < 99;
    if (lead >= 0)
        stood[0] = sc->object[lead].x, stood[1] = sc->object[lead].y;
    quake -= quake > 0;
    for (int k = 0; k < 2; k++) {
        int d = cam[k] - was[k];
        since[k] += since[k] < 99;
        if (map == sc->map_id && d && abs(d) <= 32) {
            if (still > 6 && way[k] && (d > 0) != (way[k] > 0) && since[k] < 9)
                quake = 24;
            way[k] = d, since[k] = 0;
        }
        mean[k] += ((float)cam[k] - mean[k]) * 0.1f;
        float off = (quake ? mean[k] : (float)cam[k]) - at[k], past = fabsf(off) - 2.0f;
        if (past > 0)
            at[k] += (off > 0 ? past : -past) * 0.35f;
        out[k] = at[k] + (quake ? (float)cam[k] - mean[k] : 0);
        was[k] = cam[k];
    }
    map = sc->map_id;
}

/* How far the picture goes up (px) for a head to be in it: gently, and not
   back and forth with every step. */
static float steady_nudge(float need, int fresh)
{
    static float goal, at, speed;
    static int spare;
    spare = need < goal - 1 ? spare + 1 : 0;
    if (fresh)
        goal = at = need, speed = 0, spare = 0;
    else if (need > goal + 5 || (need < goal - 12 && spare > 40) || spare > 150)
        goal = need;
    speed += (goal - at) * 0.014f - speed * 0.2366f;
    at += speed;
    return at;
}

#include "scene3d_things.h"

static int s3d_render(const ct_scene *sc, const settings *s, int pw, int ph, int ui_z,
                      float scene_amt)
{
    float a = s->effects ? scene_amt : 0.0f;
    float rs = user_render_scale > 0.0f ? user_render_scale : s->render_scale;
    int rw = pw, rh = ph;
    if (rs > 0.0f && rs < 0.995f) {
        rw = (int)lroundf(pw * rs);
        rh = (int)lroundf(ph * rs);
        rw = rw < 8 ? 8 : rw;
        rh = rh < 8 ? 8 : rh;
    }
    /* (its targets kept while menus ease it off: no remaking them each time) */
    float ao_base = user_ao >= 0.0f ? user_ao : s->ao3d, ao_amt = ao_base * a;
    if (g.float_type != GL_HALF_FLOAT)   /* its depths need half floats */
        ao_base = ao_amt = 0.0f;
    if (sc->mode == CT_SCENE_FIELD && sc->front == 2)   /* (a painting: it has no corners) */
        ao_amt = 0.0f;
    int div = user_ao_div ? user_ao_div : s->ao_div > 0 ? s->ao_div : 2;
    int aw = ao_base > 0.0f ? rw / div : 0, ah = ao_base > 0.0f ? rh / div : 0;
    if (s3d_resize(rw, rh, pw, ph, aw, ah))
        return -1;
    s3d_update(sc);
    sewer_things(sc);

    /* The camera: looking at the middle of the console's view, tilted
       back from straight down, far enough off to show about its width. */
    /* The world map has a camera of its own (a higher one, if the user
       likes), centred on the player and never stopped by edges (it wraps). */
    int world = sc->mode == CT_SCENE_WORLD;
    float zoom = world ? g.s3.wzoom : g.s3.zoom;
    float tilt_deg = (world ? g.s3.wtilt : g.s3.tilt) + g.s3.dtilt;   /* port: + the gyro's offset */
    tilt_deg = tilt_deg < 0 ? 0 : tilt_deg > 80 ? 80 : tilt_deg;
    int front = !world && sc->front;
    if (front)
        tilt_deg = 8, zoom *= sc->front == 2 ? 1.2f : 1.33f;
    if (!world && sc->afar)
        zoom *= 100.0f / (100.0f + (float)sc->afar);
    float tilt = tilt_deg * 3.14159265f / 180.0f, fovy = g.s3.fov * 3.14159265f / 180.0f;
    float aspect = (float)pw / (float)ph;   /* the picture's, at any render scale */
    /* wide: as far off as for the console's shape, so the height stays */
    float dist = 128.0f / zoom / (tanf(fovy * 0.5f) * (wide_now ? (float)ui_w / (float)ph : aspect));
    float seen_from[2] = {(float)sc->camera_x, (float)sc->camera_y};
    if (!world && !sc->vista)
        steady_view(sc, seen_from);
    float at[3] = {seen_from[0] + 128.0f, 0.0f, seen_from[1] + 120.0f};
    if (g.s3.look[0] != 0 || g.s3.look[1] != 0) {
        at[0] = g.s3.look[0];
        at[2] = g.s3.look[1];
    }
    int vista = !world && sc->vista;
    if (world || vista)
        place_ends = 0;
    lens_off = front;
    if (vista)
        s3d_vista_view(sc, vista_row(sc), at, &tilt);
    int follow = world && sc->player < sc->n_objects;
    if (follow) {   /* not where the game looks elsewhere (the opening) */
        float mw = (float)sc->map_w * 8, mh = (float)sc->map_h * 8;
        float dx = (float)sc->object[sc->player].x - at[0], dy = (float)sc->object[sc->player].y - at[2];
        dx -= mw * roundf(dx / mw);
        dy -= mh * roundf(dy / mh);
        follow = fabsf(dx) < 40 && fabsf(dy) < 40;
    }
    if (follow) {
        at[0] = (float)sc->object[sc->player].x;
        at[2] = (float)sc->object[sc->player].y + 8.0f;
    }
    /* The console's camera stops at the map's edges. This one sees
       further at the top of the picture (and wider there), so it stops
       sooner: the floor at the picture's edges stays on the map, give or
       take a margin the walls along an edge cover; a map smaller than the
       view is centered. */
    if (!world && !sc->vista) {
        int x0, z0, x1, z1;
        s3d_map_bounds(&x0, &z0, &x1, &z1);
        float m_left = 24.0f, m_top = 24.0f, m_right = 24.0f;
        const float *stay = NULL;
        int dark_over = 0;   /* (nothing but the dark past its top) */
        if (sc->area[2] > 0 && g.s3.look[0] == 0 && g.s3.look[1] == 0) {   /* other places may lie right beside this one */
            const int16_t *ar = sc->area;
            if (ar[0] > x0) x0 = ar[0], m_left = 0;
            if (ar[1] > z0) z0 = ar[1], m_top = 0;
            if (ar[2] < x1) x1 = ar[2], m_right = 0;
            if (ar[3] < z1) z1 = ar[3];
        }
        /* A place smaller than the view: nearer, until it fills the picture;
           but all the console shows of it stays in. Past sides painted to
           the edge the ground goes on, mirrored (s3d_draw). */
        {
            static int box[4], side[2], seen, up_, down_;
            static float fit = 1;
            static float stands[2];
            static int whole;   /* (all of it is in the picture, and the camera stands there) */
            static int room[4], fitted;   /* the room it is for; frames it may still settle */
            static uint32_t gen, map = ~0u;
            static int16_t ar[4];
            static int32_t cam[2];
            int fresh = map != sc->map_id || memcmp(ar, sc->area, sizeof ar);
            /* (another room of it may come into view) */
            int moved = (sc->camera_x ^ cam[0]) >> 5 || (sc->camera_y ^ cam[1]) >> 5;
            if (fresh || moved || gen != sc->map_generation || !seen || (seen < 40 && ++seen % 8 == 0)) {   /* (its colors may come late) */
                int ok = s3d_content(sc, box, side);
                if (ok && sc->front == 2 && !sc->ends_here) {   /* (a picture is never narrower than the console's) */
                    box[0] = sc->camera_x < box[0] ? sc->camera_x : box[0];
                    box[2] = sc->camera_x + 256 > box[2] ? sc->camera_x + 256 : box[2];
                }
                up_ = ok ? s3d_again(sc, box, side, 0) : 0;
                down_ = ok ? s3d_again(sc, box, side, 1) : 0;
                if (g.s3.camlog)
                    fprintf(stderr, "cam map %03X goes on above: %d, below: %d, box %d %d %d %d front %d back %d ends %d\n", sc->map_id, up_, down_, box[0], box[1], box[2], box[3], sc->front, sc->back_tiles != 0, sc->ends_here);
                seen = !ok ? 0 : fresh || !seen ? 1 : seen;
                fresh |= seen == 1;
            }
            int cut = fresh || seen < 20 || abs(sc->camera_x - cam[0]) > 32 || abs(sc->camera_y - cam[1]) > 32;
            map = sc->map_id, gen = sc->map_generation, cam[0] = sc->camera_x, cam[1] = sc->camera_y;
            memcpy(ar, sc->area, sizeof ar);
            float to = 1, t = tanf(fovy * 0.5f);
            beyond[0] = beyond[1] = -1;
            halves[0] = sc->halves[0], halves[1] = sc->halves[1], halves[2] = sc->map_w * 16;
            again[0][0] = again[1][0] = 0;
            if (seen && g.s3.fit > 0 && g.s3.look[0] == 0 && g.s3.look[1] == 0) {
                /* (everyone the console shows stays in the picture as well) */
                int in[4] = {box[0], box[1], box[2], box[3]};
                for (int k = 0; k < sc->n_objects; k++) {
                    const ct_scene_object *o = &sc->object[k];
                    int ox = o->x - sc->camera_x, oy = o->y - sc->camera_y;
                    if (!o->n_pieces || o->party || ox < 0 || ox > 256 || oy < 0 || oy > 240)
                        continue;
                    in[0] = o->x - 20 < in[0] ? o->x - 20 : in[0], in[2] = o->x + 20 > in[2] ? o->x + 20 : in[2];
                    in[1] = o->y - 40 < in[1] ? o->y - 40 : in[1], in[3] = o->y + 8 > in[3] ? o->y + 8 : in[3];
                }
                in[0] = box[0] - 6 < in[0] ? box[0] - 6 : in[0], in[2] = box[2] + 6 > in[2] ? box[2] + 6 : in[2];   /* (who stands at its side) */
                float iw = (float)(in[2] - in[0]), ih = (float)(in[3] - in[1]);
                float w = (float)(box[2] - box[0]), h = (float)(box[3] - box[1]), up = tilt + fovy * 0.5f, dn = tilt - fovy * 0.5f;
                up = up > 1.45f ? 1.45f : up;
                float z_far = dist * sinf(tilt) - dist * cosf(tilt) * tanf(up), z_near = dist * sinf(tilt) - dist * cosf(tilt) * tanf(dn > 0 ? dn : 0);
                float w_far = 2 * (dist - z_far * sinf(tilt)) * t * aspect, w_near = 2 * (dist - z_near * sinf(tilt)) * t * aspect;
                float need = fmaxf(w_far / w, (z_near - z_far) / h);
                float may = fminf(w_near / (fminf(iw, 256) + 4), (z_near - z_far) / (0.95f * fminf(ih, 224)));
                to = sc->back_tiles ? clampf(may, 1, 1.3f) : clampf(need, 1, fmaxf(1, may));   /* (a backdrop fills it already) */
                beyond[0] = sc->lava || s3d_wood_side(0) ? -1 : side[0], beyond[1] = sc->lava || s3d_wood_side(1) ? -1 : side[1];
                if (sc->front == 2) {   /* a picture: as the console frames it, on past its sides */
                    to = 1;
                    if (!sc->ends_here)
                        beyond[0] = box[0], beyond[1] = box[2];
                }
                if (box[0] > x0) x0 = box[0], m_left = 0;
                if (box[1] > z0) z0 = box[1], m_top = 0;
                uint16_t vc = 0;
                dark_over = !up_ && !sc->back_tiles && !sc->lava && !sc->front && s3d_void_color(sc, &vc) && (vc & 31) + (vc >> 5 & 31) + (vc >> 10 & 31) < 12;
                if (up_)   /* (so the camera needn't stay that far from it) */
                    again[0][0] = up_, again[0][1] = box[1], m_top = 0.6f * (float)up_;
                again[1][0] = -down_, again[1][1] = box[3];
                if (box[2] < x1) x1 = box[2], m_right = 0;
                if (box[3] < z1) z1 = box[3];
            }
            /* Found as the place comes up, then kept: who walks about in it or
               talks, and where the view goes for that, changes nothing. Only
               another room (its bounds apart from this one's) has its own. */
            if (seen && (fresh || box[0] >= room[2] || box[2] <= room[0] || box[1] >= room[3] || box[3] <= room[1]))
                fitted = 0;
            int can = seen && g.s3.fit > 0 && !sc->front && !sc->back_tiles && !sc->lava && !sc->afar && g.s3.look[0] == 0 && g.s3.look[1] == 0;
            if (!sc->front)   /* (a painting is framed as it was painted) */
                to = 1;   /* (people are as large everywhere: a small room is only in the middle) */
            if (can && fitted < 40)
                whole = box[2] - box[0] <= 360 && box[3] - box[1] <= 272 && whole_place(box, tilt, fovy, aspect, dist, 1, 1, stands) > 0;
            whole &= can;
            if (fitted < 40 || !seen || g.s3.fit <= 0 || sc->front) {
                fit = cut || fitted < 40 ? (fitted && !whole ? fminf(fit, to) : to) : fit + (to - fit) * 0.05f;
                fitted += seen && sc->brightness > 0;
                memcpy(room, box, sizeof room);
            }
            zoom *= fit;
            dist /= fit;
            stay = whole ? stands : NULL;
            place_ends = seen && !down_ && !sc->front && !sc->lava && (whole || (sc->back_tiles && box[3] - box[1] <= 272)) ? box[3] + 2 : 0;
        }
        float below = tilt - fovy * 0.5f, above = tilt + fovy * 0.5f;   /* from straight down */
        if (above > 1.45f)
            above = 1.45f;
        float near_z = dist * sinf(tilt) - dist * cosf(tilt) * tanf(below > 0 ? below : 0);
        float far_z = dist * sinf(tilt) - dist * cosf(tilt) * tanf(above);
        float far_len = dist * cosf(tilt) / cosf(above);   /* eye to the far edge's floor */
        float half_w = far_len * tanf(fovy * 0.5f) * aspect;
        float want[2] = {at[0], at[2]};
        if (z1 > z0) {
            float lo = (float)z0 - m_top - far_z, hi = (float)z1 - near_z;
            if (dark_over && lo > at[2] + 12)   /* (who stands at the top would be under the text) */
                lo = at[2] + 12;
            at[2] = lo > hi ? 0.5f * (lo + hi) : at[2] < lo ? lo : at[2] > hi ? hi : at[2];
        }
        if (x1 > x0) {
            float lo = (float)x0 - m_left + half_w, hi = (float)x1 + m_right - half_w;
            at[0] = lo > hi ? 0.5f * (lo + hi) : at[0] < lo ? lo : at[0] > hi ? hi : at[0];
        }
        if (g.s3.look[0] == 0 && g.s3.look[1] == 0) {
            /* But never so far that something the console shows is out of
               the picture: what happens there is meant to be seen. */
            float cx = seen_from[0], cz = seen_from[1];
            float mid_w = dist * tanf(fovy * 0.5f) * aspect * 0.97f;
            float lo = cz + 222.0f - near_z, hi = cz + 2.0f - far_z;
            if (lo < hi)
                at[2] = at[2] < lo ? lo : at[2] > hi ? hi : at[2];
            /* (and the leader has some of the picture over their head) */
            float before = at[2];
            int lead = sc->battle ? 0 : sc->player;
            if (lead < sc->n_objects) {
                float t = tanf(fovy * 0.5f), st = sinf(tilt), ct = cosf(tilt), tall_ = 34 * clampf(1 / st, 1, 1.4f), foot = (float)sc->object[lead].y;
                float all = foot - cz < 30 ? 0 : 40;   /* (not who is leaving there) */
                for (float up = 0; up < all && foot - cz < 224; up += 1) {
                    float dz = foot - at[2];
                    if (0.5f - 0.5f * (tall_ * st - dz * ct) / ((dist - tall_ * ct - dz * st) * t) > 0.10f)
                        break;
                    at[2] -= 1;
                }
            }
            /* (so has anyone larger the console shows from head to foot, as far
               as the leader stays in it too) */
            for (int k = 0; k < sc->n_objects && !sc->battle && sc->oam && !sc->front; k++) {
                const ct_scene_object *o = &sc->object[k];
                int head = 999;
                for (int i = 0; i < sc->n_objects && o->n_pieces && !o->party; i++) {   /* (one figure can be several; two people aren't one) */
                    const ct_scene_object *p = &sc->object[i];
                    if (p->party)
                        continue;
                    for (int j = 0; abs(p->x - o->x) <= 32 && o->y - p->y >= 0 && o->y - p->y <= 34 && j < p->n_pieces; j++) {
                        int y = sc->oam[2 * (p->piece[j] & 127)] >> 8;
                        head = y < head ? y : head;
                    }
                }
                float foot = (float)o->y - cz, tall_ = fminf(foot - (float)head, 120);
                if (head < 4 || head > 200 || tall_ < 56 || foot > 216 || o->x < sc->camera_x || o->x > sc->camera_x + 256)
                    continue;
                float t = tanf(fovy * 0.5f), st = sinf(tilt), ct = cosf(tilt), low = (float)(lead < sc->n_objects ? sc->object[lead].y : o->y);
                tall_ *= clampf(1 / st, 1, 1.4f);
                for (float up = 0; up < 120; up += 1) {
                    float dz = (float)o->y - at[2], dl = low - at[2];
                    if (0.5f - 0.5f * (tall_ * st - dz * ct) / ((dist - tall_ * ct - dz * st) * t) > 0.04f || 0.5f + 0.5f * dl * ct / ((dist - dl * st) * t) > 0.84f)
                        break;
                    at[2] -= 1;
                }
            }
            float need_up = before - at[2];
            at[2] = before;
            lo = cx + 254.0f - mid_w, hi = cx + 2.0f + mid_w;
            if (lo < hi)
                at[0] = at[0] < lo ? lo : at[0] > hi ? hi : at[0];
            /* The way off the console's view changes as it does; where a
               script sets other limits for a place, it glides there. */
            static float off[2];
            static int32_t cam[2];
            static uint32_t map = ~0u;
            static int fresh;
            if (map != sc->map_id || abs(sc->camera_x - cam[0]) > 32 || abs(sc->camera_y - cam[1]) > 32)
                fresh = 20;   /* another place, or a cut (and its limits come some frames late) */
            for (int k = 0; k < 2; k++) {
                float now = (k ? at[2] : at[0]) - want[k], go = now - off[k];
                float gone = (float)abs((k ? sc->camera_y : sc->camera_x) - cam[k]), most = 5.0f + gone;
                off[k] = fresh ? now : off[k] + (gone > 0 ? clampf(go, -most, most) : fabsf(go) < 0.02f ? go : 0.12f * clampf(go, -40, 40));
            }
            float raise = steady_nudge(need_up, fresh > 0);
            fresh -= fresh > 0;
            if (sc->front == 2)
                off[0] = 0, off[1] = (float)sc->camera_y + (sc->once_to ? 115.0f : 109.0f) - want[1];
            map = sc->map_id, cam[0] = sc->camera_x, cam[1] = sc->camera_y;
            at[0] = want[0] + off[0];
            at[2] = want[1] + off[1] - (sc->front == 2 ? 0 : raise);
            if (stay)
                at[0] = stay[0], at[2] = stay[1];
        }
    }
    /* A fight: everyone clear of the menu's bar, whichever side it is on, and
       in the picture, with some ground before them for the lens to blur: it
       is sharp as far as they stand. As they stand, not as they leap. */
    static float floor_y;   /* (the floor the camera is over) */
    if (!world && !vista) {
        static float way, far_ = 1, speed[2];
        static uint32_t fight_map;
        static int bar[2], still[11];
        static int16_t stood[11][4];
        static float top_of[11][2];   /* (over its ground, and before its feet) */
        float to_way = 0, to_far = 1;
        if (!sc->battle) {
            bar[0] = bar[1] = 0;
            memset(still, 0, sizeof still);
        } else {
            if (boxes) {
                int top = 0, low = SCHED_HEIGHT;
                for (int y = 0; y < SCHED_HEIGHT; y++) {
                    int n = 0;
                    for (int x = 2; x < SCHED_WIDTH; x += 6)
                        n += boxes[y * SCHED_WIDTH + x] == 1;
                    if (n > 30 && y < SCHED_HEIGHT / 2)
                        top = y + 1;
                    else if (n > 30 && y < low)
                        low = y;
                }
                bar[0] = top > bar[0] && top < 90 ? top : bar[0];
                bar[1] = SCHED_HEIGHT - low > bar[1] && low > 130 ? SCHED_HEIGHT - low : bar[1];
            }
            float t = tanf(fovy * 0.5f), st = sinf(tilt), ct = cosf(tilt), head[11], foot[11], on_[11], fore[11];
            float tall_ = g.s3.stretch > 0 ? g.s3.stretch : clampf(1 / st, 1, 1.4f);
            int n = 0;
            for (int k = 0; k < 11 && k < sc->n_objects; k++) {
                const ct_scene_object *o = &sc->object[k];
                int y0 = 999, fy = o->y - sc->camera_y;
                for (int j = 0; j < o->n_pieces; j++) {
                    int y = sc->oam[2 * (o->piece[j] & 127)] >> 8;
                    y0 = y < y0 && y < 224 ? y : y0;
                }
                if (y0 == 999 || abs(o->x - stood[k][0]) > 1 || abs(o->y - stood[k][1]) > 1)
                    still[k] = 0;
                if (++still[k] == 1)
                    stood[k][0] = (int16_t)o->x, stood[k][1] = (int16_t)o->y;
                if (still[k] == 16)
                    stood[k][2] = (int16_t)(fy - y0 > 100 ? 100 : fy - y0 < 24 ? 24 : fy - y0), stood[k][3] = 1;
                if (still[k] == 16) {
                    const float *q = s3d_top(k);
                    float g_ = s3d_ground(sc, k);
                    top_of[k][0] = clampf(q[0] - g_, 24, 160), top_of[k][1] = clampf(q[1] - g_ - (float)o->y, -40, 100);
                }
                if (y0 == 999 || still[k] < 16)
                    continue;
                head[n] = fmaxf((float)stood[k][2] * tall_, top_of[k][0]);
                fore[n] = top_of[k][1];
                on_[n] = clampf(s3d_ground(sc, k) - floor_y, -40, 80);   /* (what they stand on) */
                foot[n++] = (float)o->y;
            }
            float lo = (float)bar[0] / SCHED_HEIGHT + (bar[0] ? 0.02f : 0.06f), hi = 1 - fmaxf((float)bar[1] / SCHED_HEIGHT + 0.01f, 0.09f);
            for (int step = 0; n && step < 60; step++) {
                int high = 0, deep = 0;
                for (int k = 0; k < n; k++) {
                    float dz = foot[k] + on_[k] - at[2] - to_way, D = dist * to_far, up = head[k] + on_[k];
                    high |= 0.5f - 0.5f * (up * st - (dz + fore[k]) * ct) / ((D - up * ct - (dz + fore[k]) * st) * t) < lo;
                    deep |= 0.5f - 0.5f * (on_[k] * st - dz * ct) / ((D - on_[k] * ct - dz * st) * t) > hi;
                }
                if (!high && !deep)
                    break;
                if (high && deep)
                    to_far *= 1.02f;
                else
                    to_way += high ? -3.0f : 3.0f;
            }
        }
        if (fight_map != sc->map_id && !sc->battle)   /* another place */
            way = speed[0] = speed[1] = 0, far_ = 1;
        fight_map = sc->map_id;
        /* (off gently, and gently to a stop) */
        speed[0] += (to_way - way) * 0.005f - speed[0] * 0.1414f;
        speed[1] += (to_far - far_) * 0.005f - speed[1] * 0.1414f;
        way += speed[0];
        far_ += speed[1];
        at[2] += way;
        dist *= far_;
    }
    /* Up with the floor the leader is on, so nobody grows on the stairs. */
    static uint32_t floor_map;
    float to = 0;
    if (vista)
        to = 0;
    else if (!world && !(g.s3.look[0] != 0 || g.s3.look[1] != 0)) {
        int k = sc->player;
        to = k < sc->n_objects && abs(sc->object[k].x - (int)sc->camera_x - 128) < 150 && abs(sc->object[k].y - (int)sc->camera_y - 112) < 130
                 ? s3d_ground(sc, k) : s3d_floor_at(sc, at[0], at[2]);
    } else if (!world) {
        to = s3d_floor_at(sc, at[0], at[2]);
    }
    /* (Not anew with every chest opened or tile changed on a map; but at once after a cut.) */
    static int32_t floor_cam[2];
    int cut = floor_map != sc->map_id + 1u || abs(sc->camera_x - floor_cam[0]) > 32 || abs(sc->camera_y - floor_cam[1]) > 32;
    /* (nor with a ledge someone runs along, on it and off it: what holds counts) */
    static float floor_to;
    static int floor_new;
    if (!world && !cut && s3d_leaving(sc, sc->player))   /* (nor with who leaves by the stairs: the room stays where it is) */
        to = floor_to;
    floor_new = to == floor_to ? 0 : floor_new + 1;
    if (cut || floor_new > 7)
        floor_to = to;
    static float floor_speed;   /* (gently off, and gently to a stop) */
    if (cut)
        floor_y = to, floor_speed = 0;
    floor_speed += (floor_to - floor_y) * 0.014f - floor_speed * 0.2366f;
    floor_y += floor_speed;
    floor_map = sc->map_id + 1u, floor_cam[0] = sc->camera_x, floor_cam[1] = sc->camera_y;
    at[1] += floor_y;
    at[2] += floor_y + (world ? 0.0f : (float)sc->south);
    if (world)   /* up with what the party flies on */
        at[1] += 0.82f * S3D_FLIGHT * sc->lift;
    float eye[3] = {at[0], at[1] + dist * cosf(tilt), at[2] + dist * sinf(tilt)};
    float up[3] = {0.0f, sinf(tilt), -cosf(tilt)};
    if (g.s3.dyaw != 0.0f) {   /* port: the gyro's turn, about the vertical through at */
        float yaw = g.s3.dyaw * 3.14159265f / 180.0f, sy = sinf(yaw), cy = cosf(yaw);
        float h = dist * sinf(tilt);
        eye[0] = at[0] + h * sy;
        eye[2] = at[2] + h * cy;
        up[0] = -cosf(tilt) * sy;
        up[2] = -cosf(tilt) * cy;
    }
    float view[16], proj[16], mvp[16];
    m4_look(view, eye, at, up);
    m4_persp(proj, fovy, aspect, dist * 0.15f, dist * 5.0f, 1);
    m4_mul(mvp, proj, view);
    if (g.s3.camlog && !world && (g.s3.camlog > 1 || g.frame % 30 == 0)) {
        int who = sc->player < sc->n_objects ? sc->player : -1;
        fprintf(stderr, "cam zoom %.3f map %03X area %d %d %d %d size %d %d console %d %d look %.0f %.0f", (double)zoom, sc->map_id, sc->area[0], sc->area[1],
                sc->area[2], sc->area[3], sc->map_w * 16, sc->map_h * 16, sc->camera_x, sc->camera_y, (double)at[0], (double)at[2]);
        for (int k = 0; k < 5 + (who >= 0); k++) {   /* left, right, top, bottom, middle; the leader */
            static const int px[5][2] = {{8, 112}, {248, 112}, {128, 8}, {128, 216}, {128, 112}};
            float x = k < 5 ? (float)(sc->camera_x + px[k][0]) : (float)sc->object[who].x;
            float z = k < 5 ? (float)(sc->camera_y + px[k][1]) : (float)sc->object[who].y, y = k < 5 ? 0 : s3d_ground(sc, who);
            z += y;
            float q = mvp[3] * x + mvp[7] * y + mvp[11] * z + mvp[15];
            fprintf(stderr, " | %.2f %.2f", (double)((mvp[0] * x + mvp[4] * y + mvp[8] * z + mvp[12]) / q),
                    (double)((mvp[1] * x + mvp[5] * y + mvp[9] * z + mvp[13]) / q));
        }
        if (who >= 0)
            fprintf(stderr, " at %d %d", sc->object[who].x - sc->camera_x, sc->object[who].y - sc->camera_y);
        fprintf(stderr, "\n");
    }
    if (world) {
        s3d_world_view(sc, eye, at, up, fovy, dist, rw, rh);   /* snapped to the render target */
    } else {
        n_copies = 1;
        copies[0][0] = copies[0][1] = 0.0f;
        cloud_ni = 0;
        s3d_view v = s3d_make_view(eye, at, up, fovy, dist, rw, rh);
        if (!front)
            s3d_snap_sprites(&v, &g.s3.spr);
        p_glBindVertexArray(g.s3.vao[1]);
        s3d_upload(g.s3.vbo[1], g.s3.ebo[1], &g.s3.spr, GL_STREAM_DRAW);
        p_glBindVertexArray(g.vao);
    }

    /* The key light, low from the south-west: lights the walls facing the
       camera, and casts shadows back and to the right. */
    float L[3] = {-0.5f, 0.75f, 0.45f};
    sun_go(sc);
    if (world || low_sun || (sc->sky && !front && !sc->vista))   /* (others have a light that is part of their picture) */
        memcpy(L, sun_dir, sizeof L);
    v3_norm(L);
    /* A room its windows light: what stands on the floor has its shadow away
       from them, the way their light falls (uBeam). The walls are lit as ever. */
    float cast[3] = {L[0], L[1], L[2]};
    int by_window = 0;
    for (int k = 0; k < n_beams && !world && !low_sun && !sc->sky && !front && !sc->vista; k++)
        by_window |= sc->area[2] <= 0 || (beams[k][1] > sc->area[0] && beams[k][0] < sc->area[2] && beams[k][4] > sc->area[1] && beams[k][4] - beams[k][3] < sc->area[3]);
    if (by_window)
        cast[0] = -0.3f, cast[1] = 0.95f, cast[2] = -0.75f, v3_norm(cast);
    float R = 300.0f / zoom * (wide_now ? sqrtf((float)pw / (float)ui_w) : 1.0f), far_ = 1200.0f;
    float lmvp[16];
    float mid[3] = {at[0], at[1], at[2]};
    if (world) {   /* (from high up the middle of the picture is further on, and more is in it) */
        mid[1] = 0;
        mid[2] -= at[1] * tanf(tilt);
        R *= 1 + at[1] / (dist * cosf(tilt));
    }
    shadow_matrix(lmvp, cast, mid, R, far_);

    p_glEnable(GL_DEPTH_TEST);
    p_glDepthFunc(world ? GL_LEQUAL : GL_LESS);   /* the world map's front layer: on the same corners */
    p_glDepthMask(1);

    /* Shadow map: what stands up (walls, roofs, sprites). */
    int PS = world ? P3_WSHADOW : P3_SHADOW;
    p_glUseProgram(g.prog[PS]);
    p_glUniform1f(U(PS, "uTallest"), low_sun && !world ? 27.0f : by_window ? 20.0f : 1e6f);
    shadow_draw(PS, lmvp);
    light_lamps(sc, at);
    mood_now = moods[world ? CT_MOOD_DAY : dim_sky ? CT_MOOD_NIGHT
                     : sc->mood < CT_MOOD_COUNT ? sc->mood : CT_MOOD_PLAIN];
    hours_step();
    hours_mood(sc, &mood_now);
    if (!world && sc->mood == CT_MOOD_HOME)   /* lamps and the fire are left */
        for (int k = 0; k < 3; k++)
            mood_now.tint[k] *= 1 - night_now * (k == 0 ? 0.13f : k == 1 ? 0.18f : 0.16f);
    s3d_life_hour(open_air(sc) ? night_now : 0);
    int day = (world || (sc->sky && !dim_sky && !front && !sc->vista)) && !(open_air(sc) && night_now > 0.5f);
    for (int k = 0; (day || (low_sun && !world)) && k < 3; k++)   /* a low sun is a little warmer */
        mood_now.key[k] *= (1 + (sun_low - 0.5f) * (k == 0 ? 0.05f : k == 1 ? -0.01f : -0.14f)) * (!world && low_sun ? k == 0 ? 3.4f : k == 1 ? 2.5f : 1.7f : 1);
    if (!world)
        find_accent(sc, day);
    if (!world)   /* under a rain cloud */
        for (int k = 0; k < 3; k++)
            mood_now.tint[k] *= (1.0f - rain_amt * (k == 0 ? 0.26f : k == 1 ? 0.20f : 0.10f)) * (1.0f - snow_amt * (k == 0 ? 0.28f : k == 1 ? 0.21f : 0.13f));
    n_feet_ = world ? 0 : n_feet_;
    if (!world)
        find_feet_(sc, at);
    n_who = 0;
    if ((n_lit || n_beams || ((falling(sc) || rain_amt > 0.02f) && weather_on())) && !world) {
        p_glUseProgram(g.prog[PS]);
        draw_top(at, (falling(sc) || rain_amt > 0.02f) && weather_on());
    }
    prof_mark("s3d_shadow");

    /* The surfaces. */
    const float *fog = mood_now.haze;   /* with distance */
    float void_[3] = {0.07f, 0.075f, 0.09f};   /* around the map */
    uint16_t vc;
    if (!world && s3d_around_color(sc, &vc)) {   /* the map's own, where it has one */
        void_color(calm_void(sc, vc), sc->battle, void_);
    }
    p_glBindFramebuffer(GL_FRAMEBUFFER, g.s3.fbo);
    p_glViewport(0, 0, rw, rh);
    float bright = sc->brightness / 15.0f;
    p_glClearColor(void_[0] * bright, void_[1] * bright, void_[2] * bright, 1.0f);
    p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p_glClearColor(0, 0, 0, 0);
    if (!world && sc->back_tiles) {   /* what the place hangs in front of */
        int P = P3_BACK;
        p_glUseProgram(g.prog[P]);
        p_glDisable(GL_DEPTH_TEST);
        p_glDepthMask(0);
        bind_tex(0, g.s3.t_vram);
        bind_tex(1, g.s3.t_cgram);
        bind_tex(13, g.s3.t_back);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, CT_SCENE_STRIDE, CT_SCENE_STRIDE, GL_RED_INTEGER,
                          GL_UNSIGNED_SHORT, sc->back_tiles);
        p_glUniform1i(U(P, "uVram"), 0);
        p_glUniform1i(U(P, "uCgram"), 1);
        p_glUniform1i(U(P, "uMap"), 13);
        p_glUniform4i(U(P, "uSize"), sc->back_w, sc->back_h, sc->back_chr, ph);
        float k = (float)rw / (float)pw;
        p_glUniform4f(U(P, "uAt"), (float)sc->back_x, (float)sc->back_y, (float)ui_x * k, (float)ui_w * k);
        p_glUniform1f(U(P, "uBright"), bright);
        p_glUniform1i(U(P, "uStill"), sc->back_still);
        float seam[2] = {0}, way = 0;   /* (that side on the screen: where at the top, and at the foot) */
        if (sc->dark_side && g.s3.look[0] == 0 && g.s3.look[1] == 0) {
            float X = sc->dark_side & 1 ? 0.0f : 16.0f * (float)sc->map_w, sx[2], sy[2];
            for (int i = 0; i < 2; i++) {
                float q[4];
                for (int j = 0; j < 4; j++)
                    q[j] = mvp[j] * X + mvp[4 + j] * (i ? 0.0f : 160.0f) + mvp[8 + j] * at[2] + mvp[12 + j];
                sx[i] = (0.5f + 0.5f * q[0] / q[3]) * (float)rw, sy[i] = 0.5f - 0.5f * q[1] / q[3];
            }
            float per = (sx[1] - sx[0]) / (sy[1] - sy[0]);
            seam[0] = sx[0] - per * sy[0], seam[1] = seam[0] + per;
            way = (sc->dark_side & 1 ? -1.0f : 1.0f) / (0.30f * (float)rw);
        }
        p_glUniform3f(U(P, "uSeam"), seam[0], seam[1], way);
        p_glUniform1f(U(P, "uRim"), (float)sc->back_rim / 255.0f);
        p_glUniform4f(U(P, "uDisc"), sc->back_disc[0], sc->back_disc[1], sc->back_disc[2], (float)(g.frame % 360000u) / 60.0f);
        int math = math_tex && math_on;
        bind_tex(9, math_tex ? math_tex : g.t_mat);
        p_glUniform1i(U(P, "uMath"), 9);
        p_glUniform1f(U(P, "uMathAmt"), math ? 1.0f : 0.0f);
        float beam[4] = {0};
        if (math && math_foot > 0) {   /* (as scene3d.frag stands it up) */
            float C[3] = {eye[0], at[1], math_foot + (float)sc->camera_y + at[1]}, to[3] = {0, C[1] - eye[1], C[2] - eye[2]};
            float l = sqrtf(to[1] * to[1] + to[2] * to[2]), sx[2], sy[2];
            for (int i = 0; i < 2; i++) {   /* the corners top left and bottom right */
                float h = math_foot - 224.0f * (float)i, q[4];
                float v[3] = {(float)sc->camera_x + 256.0f * (float)i, C[1] - to[2] / l * h, C[2] + to[1] / l * h};
                for (int j = 0; j < 4; j++)
                    q[j] = mvp[j] * v[0] + mvp[4 + j] * v[1] + mvp[8 + j] * v[2] + mvp[12 + j];
                sx[i] = (0.5f + 0.5f * q[0] / q[3]) * (float)rw, sy[i] = 0.5f + 0.5f * q[1] / q[3];   /* (the picture is made upside down) */
            }
            beam[0] = sx[0], beam[1] = sx[1] - sx[0], beam[2] = sy[0], beam[3] = sy[1] - sy[0];
        }
        p_glUniform4f(U(P, "uBeam"), beam[0], beam[1], beam[2], beam[3]);
        p_glDrawArrays(GL_TRIANGLES, 0, 3);
        p_glEnable(GL_DEPTH_TEST);
        p_glDepthMask(1);
    }
    /* port: the models' program gets the same (asset packs) */
    /* pass -1: a room's third layer on every surface, blended as the console does */
    for (int pass = g.m_ni ? 1 : 0; pass >= (fog_mode && fog_on ? -1 : 0); pass--) {
    int P = pass > 0 ? P3_MSCENE : world || pass < 0 ? P3_WSCENE : P3_SCENE;
    p_glUseProgram(g.prog[P]);
    p_glUniformMatrix4fv(U(P, "uMVP"), 1, GL_FALSE, mvp);
    p_glUniformMatrix4fv(U(P, "uLightMVP"), 1, GL_FALSE, lmvp);
    p_glUniform1i(U(P, "uVram"), 0);
    p_glUniform1i(U(P, "uCgram"), 1);
    p_glUniform1i(U(P, "uShadowMap"), 2);
    p_glUniform1i(U(P, "uLightMap"), 3);
    p_glUniform1i(U(P, "uEdges"), 5);
    if (pass == 0) {
        int rows;
        const uint8_t *px = s3d_edges(&rows);
        bind_tex(5, g.s3.t_edges);
        if (rows)
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, S3D_EDGE_ROW * 8, rows * 8, GL_RGBA_INTEGER,
                              GL_UNSIGNED_BYTE, px);
    }
    bind_tex(5, g.s3.t_edges);
    bind_tex(0, g.s3.t_vram);
    bind_tex(1, g.s3.t_cgram);
    bind_tex(2, g.s3.t_shadow);
    bind_tex(3, g.emit[0].tex);
    /* port: asset packs (tileTexel), units 10-12 */
    p_glUniform1i(U(P, "uPack"), g.pack3d_on);
    p_glUniform1i(U(P, "uPackLut"), 10);
    p_glUniform1i(U(P, "uPackRects"), 11);
    p_glUniform1i(U(P, "uPackAtlas"), 12);
    bind_tex(10, g.t_pack_lut);
    bind_tex(11, g.t_pack_rects);
    p_glActiveTexture(GL_TEXTURE0 + 12);
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, g.t_pack_atlas);
    p_glUniform3f(U(P, "uLightDir"), L[0], L[1], L[2]);
    p_glUniform4f(U(P, "uCast"), cast[0], cast[1], cast[2], by_window ? 1.0f : 0.0f);
    p_glUniform3f(U(P, "uKey"), mood_now.key[0], mood_now.key[1], mood_now.key[2]);
    low_light = clampf(fmaxf(dark_amt, mood_now.dim > 0 || dim_sky ? 1.0f : open_air(sc) ? 0.8f * night_now : 0), 0, 1);
    float less = 0.66f + 0.10f * low_light;   /* (the lit floor keeps its colors: only the shade is deeper) */
    p_glUniform3f(U(P, "uAmbient"), less * mood_now.shade[0], less * mood_now.shade[1], less * mood_now.shade[2]);
    p_glUniform3f(U(P, "uEye"), eye[0], eye[1], eye[2]);
    p_glUniform4f(U(P, "uNearEye"), eye[0], eye[1], eye[2], 1.0f);
    p_glUniform3f(U(P, "uCam"), (float)sc->camera_x, (float)sc->camera_y, at[1]);
    s3d_light_uniforms(P, sc, world, a);
    p_glUniform4f(U(P, "uFog"), fog[0], fog[1], fog[2], 0.6f * s->haze / 0.5f);
    p_glUniform4f(U(P, "uDepth"), dist, dist * 1.6f, bright, 0.80f * s->shadow * a);
    /* (the console's bright spots: less where the lamps are known) */
    p_glUniform4f(U(P, "uMisc"), s->point_light * a * (0.25f + 0.75f * dark_amt) * (1.0f - 0.65f * lamp_amt), dist * 1.25f,
                  dist * 3.5f, 1.0f / S3D_SHADOW_SIZE);
    if (pass <= 0) {
        int mix = !world && mix_mode && sc->layer[1].present && sc->layer[1].bpp == 4;
        bind_tex(13, g.s3.t_back);
        if (!pass && mix)
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, CT_SCENE_STRIDE, CT_SCENE_STRIDE, GL_RED_INTEGER,
                              GL_UNSIGNED_SHORT, sc->layer[1].tiles);
        p_glUniform1i(U(P, "uBackMap"), 13);
        bind_tex(14, world ? g.s3.t_shore : g.s3.t_flow);
        p_glUniform1i(U(P, "uFlow"), 14);
        bind_tex(15, g.s3.t_plain);
        p_glUniform1i(U(P, "uPlain"), 15);
        p_glUniform1f(U(P, "uFlames"), g.s3.fx > 0 ? 1.0f : 0.0f);
        p_glUniform2i(U(P, "uVeil"), veil[0], veil[1]);
        p_glUniform2i(U(P, "uMix"), mix ? mix_mode : 0, sc->layer[1].chr_base);
    }
    if (pass < 0) {
        bind_tex(7, g.s3.t_overlay);
        p_glUniform1i(U(P, "uPassKind"), fog_main ? 3 : 2);
        p_glUniform1i(U(P, "uOverlayChr"), sc->layer[2].chr_base);
        p_glUniform4f(U(P, "uOverlay"), (float)(sc->overlay_x - sc->camera_x),
                      (float)(sc->overlay_y - sc->camera_y), 8.0f * sc->overlay_w,
                      8.0f * sc->overlay_h);
        p_glUniform4f(U(P, "uCloud"), 0.0f, fog_mode == 1 ? 1.0f : 0.5f, 1.0f, sc->vapor == CT_VAPOR_LIGHTS ? 1.0f : 0.0f);
        p_glUniform4f(U(P, "uOnce"), (float)sc->camera_x, (float)sc->camera_y, (float)overlay_once(sc), fog_mode >= 3 ? 1.0f : 0.0f);
        p_glUniform3f(U(P, "uOffset"), 0.0f, 0.0f, 0.0f);
        p_glDepthFunc(GL_LEQUAL);   /* the same surfaces */
        p_glDepthMask(0);
        p_glEnable(GL_BLEND);
        if (fog_mode == 3 || sc->vapor == CT_VAPOR_LIGHTS)        /* added */
            p_glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
        else if (fog_mode == 4)   /* taken away: near enough, the color filtered out */
            p_glBlendFuncSeparate(GL_ZERO, GL_ONE_MINUS_SRC_COLOR, GL_ZERO, GL_ONE);
        else
            p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        s3d_draw(0, P);   /* (one copy, no offset) */
        p_glDisable(GL_BLEND);
        p_glDepthMask(1);
        p_glDepthFunc(GL_LESS);
        continue;
    }
    if (pass) {
        models_draw(P, (const float (*)[2])copies, n_copies);
        continue;
    }
    if (world) {   /* the world map's (scene3d_world.c) */
        bind_tex(6, g.s3.t_world_nrm);
        bind_tex(7, g.s3.t_overlay);
        p_glUniform1i(U(P, "uPassKind"), 0);
        p_glUniform1f(U(P, "uTime"), (float)(g.frame % 36000u) / 60.0f);
        p_glUniform1i(U(P, "uOverlayChr"), sc->layer[2].chr_base);
        p_glUniform4f(U(P, "uOverlay"), (float)sc->overlay_x, (float)sc->overlay_y,
                      8.0f * sc->overlay_w, 8.0f * sc->overlay_h);
        p_glUniform4f(U(P, "uCloud"), S3D_CLOUD_Y, sc->overlay_blend / 16.0f * 0.8f,
                      cloud_ni ? 0.45f * a * g.s3.clouds : 0.0f, 0.0f);   /* (else sky.frag's) */
        /* where the line of sight to the point looked at crosses the
           overlay: it thins out there, so it never hides the player */
        float t = eye[1] > S3D_CLOUD_Y ? (eye[1] - S3D_CLOUD_Y) / (eye[1] - at[1]) : 0.0f;
        p_glUniform2f(U(P, "uCloudClear"), eye[0] + (at[0] - eye[0]) * t,
                      eye[2] + (at[2] - eye[2]) * t);
    }
    s3d_draw(0, P);
    }
    int P = world ? P3_WSCENE : P3_SCENE;
    if (world && cloud_ni) {   /* the overlay plane, blended over (its alpha: opacity) */
        p_glDepthMask(0);
        p_glEnable(GL_BLEND);
        p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        p_glUniform1i(U(P, "uPassKind"), 1);
        p_glBindVertexArray(g.s3.vao[1]);
        p_glDrawElements(GL_TRIANGLES, cloud_ni, GL_UNSIGNED_INT,
                         (const void *)(sizeof(uint32_t) * (size_t)cloud_first));
        p_glBindVertexArray(g.vao);
        p_glUniform1i(U(P, "uPassKind"), 0);
        p_glDisable(GL_BLEND);
        p_glDepthMask(1);
    }
    p_glDisable(GL_DEPTH_TEST);
    prof_mark("s3d_scene");

    /* Ambient occlusion at the render size / ao_div: its input from
       the render-size depth and material (aoprep.frag), the occlusion
       (ssao.frag), its bilateral blur, H and V. Applied by EASU below, or
       at the native render scale where the picture is read
       (scene3d_pic.frag). */
    g.s3.ao_amt = ao_amt;
    if (ao_amt > 0.0f) {
        float near_ = dist * 0.15f, far_ = dist * 5.0f;   /* m4_persp's above */
        p_glUseProgram(g.prog[P3_AOPREP]);
        p_glUniform1i(U(P3_AOPREP, "uDepth"), 0);
        p_glUniform1i(U(P3_AOPREP, "uMat"), 1);
        bind_tex(0, g.s3.t_depth);
        bind_tex(1, g.s3.t_mat);
        p_glUniform4f(U(P3_AOPREP, "uProj"), proj[0], proj[5], near_, far_);
        p_glUniform1f(U(P3_AOPREP, "uFocus"), dist);
        draw_to(g.s3.ao[2].fbo, g.s3.ao[2].w, g.s3.ao[2].h);
        prof_mark("s3d_aoprep");
        p_glUseProgram(g.prog[P3_AO]);
        p_glUniform1i(U(P3_AO, "uPrep"), 0);
        bind_tex(0, g.s3.ao[2].tex);
        p_glUniformMatrix4fv(U(P3_AO, "uView"), 1, GL_FALSE, view);
        p_glUniform4f(U(P3_AO, "uProj"), proj[0], proj[5], near_, far_);
        int n = div > 2 ? 8 : 12;   /* samples */
        float kernel[16 * 3];
        s3d_ao_kernel(kernel, n);
        p_glUniform3fv(U(P3_AO, "uKernel"), n, kernel);
        p_glUniform3f(U(P3_AO, "uRadius"), g.s3.ao_radius, (float)n, dist);
        p_glUniform1i(U(P3_AO, "uScene"), 1);
        bind_tex(1, g.s3.t_color);
        p_glUniform1f(U(P3_AO, "uBounce"), g.s3.bounce * a * (!world && sc->sewer ? 1.9f : 1.0f));
        p_glUniform1f(U(P3_AO, "uEyeY"), eye[1]);
        p_glUniform1f(U(P3_AO, "uRange"), dist * 1.6f);   /* scene3d.frag's uDepth */
        draw_to(g.s3.ao[0].fbo, g.s3.ao[0].w, g.s3.ao[0].h);
        prof_mark("s3d_ao");
        p_glUseProgram(g.prog[P3_AOBLUR]);
        p_glUniform1i(U(P3_AOBLUR, "uSrc"), 0);
        bind_tex(0, g.s3.ao[0].tex);
        p_glUniform2f(U(P3_AOBLUR, "uDir"), 1.0f / g.s3.ao[0].w, 0.0f);
        draw_to(g.s3.ao[1].fbo, g.s3.ao[1].w, g.s3.ao[1].h);
        bind_tex(0, g.s3.ao[1].tex);
        p_glUniform2f(U(P3_AOBLUR, "uDir"), 0.0f, 1.0f / g.s3.ao[1].h);
        draw_to(g.s3.ao[0].fbo, g.s3.ao[0].w, g.s3.ao[0].h);
        prof_mark("s3d_aoblur");
    }
    /* What flies has clouds under it: real ones for the console's picture. */
    float below[3];
    int land = world && sc->sky_art;
    int isles = !world && sc->sky_art;   /* (places on such a land: straight above them) */
    if (isles)
        below[0] = 0.90f, below[1] = 0.95f, below[2] = 1.0f;
    if (land)   /* (the same from a land that floats, and the sky over them) */
        below[0] = 0.96f, below[1] = 0.97f, below[2] = 1.0f;
    /* The time machine over the land: the clouds it races over are the third
       layer's (text boxes are too, so their color is kept), on plain ground. */
    int race = races(sc) && !world && !land && !isles && !clouds_below(sc, below);
    if (race) {
        float c[3];
        vapor_color(sc, c);
        for (int k = 0; k < 3; k++)
            below[k] = 0.35f * below[k] + 0.65f * c[k];
        float l_ = 0.3f * below[0] + 0.6f * below[1] + 0.1f * below[2], up_ = fmaxf(1, 0.40f / fmaxf(l_, 0.05f));   /* (never lost in the dark) */
        for (int k = 0; k < 3; k++)
            below[k] = up_ * (0.5f * below[k] + 0.5f * l_ * (k == 2 ? 1.12f : 1));
    }
    if (g.s3.clouds > 0 && (race || land || isles || (!world && !sc->battle && sc->flying && clouds_below(sc, below)))) {
        static uint32_t map = ~0u;
        static int was[2];
        float *gone = gone_by;
        int still = land || isles, w = still ? 1536 : 8 * sc->back_w, h = still ? 1024 : 8 * sc->back_h;
        int here[2] = {still ? 0 : sc->back_x, still ? 0 : sc->back_y};
        int d[2] = {here[0] - was[0], here[1] - was[1]};
        was[0] = here[0], was[1] = here[1];
        if (map != sc->map_id)
            map = sc->map_id, d[0] = d[1] = 0;
        d[0] = ((d[0] + w / 2) % w + w) % w - w / 2;
        d[1] = ((d[1] + h / 2) % h + h) % h - h / 2;
        if (race)
            d[0] = 0, d[1] = -9;
        p_glUseProgram(g.prog[P3_BELOW]);
        p_glUniform1f(U(P3_BELOW, "uRace"), race ? 1.0f : 0.0f);
        gone[0] = fmodf(gone[0] + (float)d[0], 65536.0f);
        gone[1] = fmodf(gone[1] + (float)d[1], 65536.0f);
        s3d_view v = s3d_make_view(eye, at, up, fovy, dist, rw, rh);
        float line = -1;
        if (land) {
            float q[2];
            for (int k = 0; k < 2; k++)
                q[k] = mvp[k ? 3 : 1] * at[0] + mvp[k ? 11 : 9] * (float)sc->sky_line + mvp[k ? 15 : 13];
            line = 0.5f + 0.5f * q[0] / q[1];   /* (the picture is kept from its top down) */
        }
        p_glUseProgram(g.prog[P3_BELOW]);
        p_glUniform1f(U(P3_BELOW, "uLine"), line);
        float light = 0.3f * below[0] + 0.6f * below[1] + 0.1f * below[2];
        int P = P3_BELOW;
        p_glUseProgram(g.prog[P]);
        p_glUniform1i(U(P, "uDepth"), 0);
        bind_tex(0, g.s3.t_depth);
        p_glUniform3f(U(P, "uEye"), eye[0], eye[1], eye[2]);
        p_glUniform3f(U(P, "uRight"), v.right[0], v.right[1], v.right[2]);
        p_glUniform3f(U(P, "uUp"), v.up[0], v.up[1], v.up[2]);
        p_glUniform3f(U(P, "uFwd"), v.fwd[0], v.fwd[1], v.fwd[2]);
        p_glUniform4f(U(P, "uProj"), proj[0], proj[5], dist * 0.15f, dist * 5.0f);
        p_glUniform4f(U(P, "uGone"), gone[0], gone[1], (float)(g.frame % 360000u) / 60.0f, bright);
        p_glUniform3f(U(P, "uCol"), below[0], below[1], below[2]);
        p_glUniform2f(U(P, "uSun"), light > 0.5f && !land ? 0.30f * g.s3.rays : 0.0f, light > 0.5f ? 0.62f : 0.40f);
        p_glUniform1f(U(P, "uOver"), !world && sc->afar ? 0.80f * g.s3.clouds : 0.0f);
        p_glUniform1f(U(P, "uAspect"), aspect);
        p_glEnable(GL_BLEND);
        p_glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        draw_to(g.s3.fbo_lit, rw, rh);
        p_glDisable(GL_BLEND);
        prof_mark("s3d_below");
    }

    /* The light in the air, added on (the depth in its alpha stays). */
    float out_ = sc->mode == CT_SCENE_FIELD && sc->sky ? 0.34f * g.s3.rays * a * (1.0f - dark_amt) * (1.0f - clampf(rain_amt + snow_amt, 0, 1)) * (dim_sky ? 0.3f : open_air(sc) ? 1 - 0.75f * night_now : 1.0f) : 0.0f;
    if (!world && low_sun)   /* (it comes through the railing) */
        out_ = 0.62f * g.s3.rays * a;
    float in_ = !world && n_beams ? 0.75f * g.s3.rays * a : 0.0f;
    float mist[3] = {0}, thick = !world && !(races(sc) && g.s3.clouds > 0) && fog_mode && sc->vapor && sc->vapor != CT_VAPOR_LIGHTS && !(falling(sc) && !weather_on()) ? vapor_color(sc, mist) * a : 0.0f;
    if (falling(sc))   /* (most of it is the flakes; rain leaves the air grey) */
        thick *= sc->vapor == CT_VAPOR_SNOW ? 0.55f : 0.0f;
    else if (fmaxf(mist[0], fmaxf(mist[1], mist[2])) < 0.3f)   /* (the shade of something far up: it lies on the ground, no smoke) */
        thick *= 0.35f;
    if (out_ > 0.0f || in_ > 0.0f || (n_lit && !world) || thick > 0.0f) {
        s3d_view v = s3d_make_view(eye, at, up, fovy, dist, rw, rh);
        p_glUseProgram(g.prog[P3_RAYS]);
        p_glUniform1i(U(P3_RAYS, "uDepth"), 0);
        p_glUniform1i(U(P3_RAYS, "uShadowMap"), 2);
        bind_tex(0, g.s3.t_depth);
        bind_tex(2, g.s3.t_shadow);
        p_glUniformMatrix4fv(U(P3_RAYS, "uLightMVP"), 1, GL_FALSE, lmvp);
        p_glUniform3f(U(P3_RAYS, "uEye"), eye[0], eye[1], eye[2]);
        p_glUniform3f(U(P3_RAYS, "uRight"), v.right[0], v.right[1], v.right[2]);
        p_glUniform3f(U(P3_RAYS, "uUp"), v.up[0], v.up[1], v.up[2]);
        p_glUniform3f(U(P3_RAYS, "uFwd"), v.fwd[0], v.fwd[1], v.fwd[2]);
        p_glUniform4f(U(P3_RAYS, "uProj"), proj[0], proj[5], dist * 0.15f, dist * 5.0f);
        p_glUniform3f(U(P3_RAYS, "uLightDir"), cast[0], cast[1], cast[2]);
        p_glUniform1f(U(P3_RAYS, "uLowSun"), low_sun && !world ? 1.0f : 0.0f);
        p_glUniform4f(U(P3_RAYS, "uAir"), out_, in_, bright * (1 - clampf(2.5f * fminf(flash_add[0], fminf(flash_add[1], flash_add[2])), 0, 1)), (float)(g.frame % 360000u) / 60.0f);
        s3d_light_uniforms(P3_RAYS, sc, world, a);
        p_glUniform4f(U(P3_RAYS, "uVapor"), 0.034f * thick, sc->vapor == CT_VAPOR_MIST ? 46.0f : 62.0f,
                      sc->vapor == CT_VAPOR_MIST ? 1.0f : 0.0f, fog_mode == 3 ? 0.35f : 1.0f);
        if (thick > 0.0f)
            p_glUniform3f(U(P3_RAYS, "uVaporCol"), mist[0], mist[1], mist[2]);
        draw_to(g.s3.air.fbo, g.s3.air.w, g.s3.air.h);
        p_glEnable(GL_BLEND);
        p_glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        p_glUseProgram(g.prog[P3_ADD]);
        p_glUniform1i(U(P3_ADD, "uSrc"), 0);
        p_glUniform1i(U(P3_ADD, "uMat"), 1);
        bind_tex(1, g.s3.t_mat);
        {   /* (a mist stays out of the black about a place) */
            float one = 1.0f / (2.0f * dist * tanf(0.5f * fovy));
            p_glUniform3f(U(P3_ADD, "uEdge"), one * (float)rh / (float)rw, one, !world && !sc->vista && thick > 0.0f ? 1.0f : 0.0f);
        }
        p_glUniform1f(U(P3_ADD, "uActors"), thick > 0.0f ? 0.45f : 0.25f);   /* the haze is behind them, mostly */
        bind_tex(0, g.s3.air.tex);
        draw_to(g.s3.fbo_lit, rw, rh);
        p_glDisable(GL_BLEND);
        prof_mark("s3d_rays");
    }

    /* The water and the light in the air, over it all (its depth read, not written). */
    int alive = user_life && g.s3.life > 0, n_air = 0;
    weather_what air[12];
    if (!world)
        weather_wind(sc);
    if (a > 0.02f)
        n_air = weather_list(sc, a, air);
    float side = dist * tanf(fovy * 0.5f) * aspect * 1.25f;
    if (g.s3.fx > 0)
        s3d_pits_step(sc, &g.s3.map, at, side, world ? NULL : room_at);
    if (!world && g.s3.fx > 0) {
        float st = g.s3.stretch > 0 ? g.s3.stretch : clampf(1 / sinf(tilt), 1, 1.4f);
        s3d_view look = s3d_make_view(eye, at, up, fovy, dist, rw, rh);
        int on_ = whole_part - 4;
        bolt_pic = s3d_bolt_picture(sc, sc->battle && whole_part >= 4 ? whole_px : NULL, whole_part < 15 && on_ < sc->n_objects ? on_ : -1, whole_part < 15 && on_ >= 0 && on_ < sc->n_objects ? s3d_ground(sc, on_) : floor_y);
        if (!sc->battle)
            bolt_pic = s3d_bolt_field(sc, &g.s3.map);
        spell_pic = !bolt_pic && s3d_spell_picture(sc, sc->battle && !sheet_on && whole_part >= 4 && ice_who < 0 ? whole_px : NULL);
        s3d_ice_step(sc, ice_who, sc->ice == 1, &look, st);
        s3d_bolt_step(sc, &look, st);
        s3d_spell_step(sc, &look, st);
        s3d_stars_step(sc);
    }
    if (alive) {
        for (int k = g.s3.life > 1.5f ? (int)g.s3.life : 1; k > 0; k--)
            s3d_life_step(sc, at, side, rain_amt, world ? NULL : sc->battle && math_on ? lit_at : room_at);
    }
    float fade[3], bleach[3];
    place_fade(sc, fade, bleach);
    /* A place has an end: what drifts or lives there stays out of the black about it. */
    int in_place = !world && !sc->vista;
    float world_px = (float)rh / (2.0f * dist * tanf(0.5f * fovy));
    for (int turn = -1; turn < 7; turn++) {
        int set = turn < 0 ? 7 : turn < 2 && !world && s3d_fx_gates() ? 1 - turn : turn;   /* (what grows and lives about a gate is behind it) */
        if (set >= 3 ? world || g.s3.fx <= 0 || a < 0.02f : set == 2 ? g.s3.fx <= 0 || a < 0.02f : set ? !alive || a < 0.02f : world || g.s3.fx <= 0)
            continue;
        s3d_view v = s3d_make_view(eye, at, up, fovy, dist, rw, rh);
        int n;
        const s3d_drop *q = set == 7 ? s3d_stars_draw(&v, &n) : set == 6 ? s3d_spell_draw(&v, &n) : set == 5 ? s3d_stage_draw(sc, (float)(g.frame % 360000u) / 60.0f, &n) : set == 4 ? s3d_bolt_draw(&v, &n) : set == 3 ? s3d_ice_draw(&v, &n) : set == 2 ? s3d_pits_draw(&v, &n) : set ? s3d_life_draw(&v, L, &n) : s3d_fx_drops(v.right, v.up, &n);
        if (set == 1 && n && sc->battle && sc->spell & CT_SPELL_DARK) {
            static s3d_drop *dim_;
            static int room_for;
            if (n > room_for)
                dim_ = realloc(dim_, (size_t)(room_for = n) * sizeof *dim_);
            for (int i = 0; dim_ && i < n; i++)
                dim_[i] = q[i], dim_[i].amt *= s3d_spell_hides(&v, (const float[3]){q[i].x, q[i].y, q[i].z});
            q = dim_ ? dim_ : q;
        }
        if (n) {
            int P = P3_DROPS;
            p_glUseProgram(g.prog[P]);
            p_glUniform1i(U(P, "uDepth"), 0);
            p_glUniform1i(U(P, "uMath"), 9);
            bind_tex(9, math_tex ? math_tex : g.t_mat);
            p_glUniform3f(U(P, "uFaded"), fade[0], fade[1], fade[2]);
            p_glUniform3f(U(P, "uBleached"), bleach[0], bleach[1], bleach[2]);
            p_glUniform3f(U(P, "uMathAt"), (float)sc->camera_x, (float)sc->camera_y, !world && sc->battle && math_tex && math_on ? 1.0f : 0.0f);
            p_glUniform1i(U(P, "uShadowMap"), 2);
            bind_tex(0, g.s3.t_depth);
            bind_tex(2, g.s3.t_shadow);
            p_glUniform1i(U(P, "uMat"), 10);
            bind_tex(10, g.s3.t_mat);
            p_glUniform3f(U(P, "uEdge"), world_px / (float)rw, world_px / (float)rh, in_place && set == 1 ? 1.0f : 0.0f);
            p_glUniformMatrix4fv(U(P, "uMVP"), 1, GL_FALSE, mvp);
            p_glUniformMatrix4fv(U(P, "uLightMVP"), 1, GL_FALSE, lmvp);
            p_glUniform3f(U(P, "uEye"), eye[0], eye[1], eye[2]);
            p_glUniform3f(U(P, "uFwd"), v.fwd[0], v.fwd[1], v.fwd[2]);
            p_glUniform4f(U(P, "uProj"), dist * 0.15f, dist * 5.0f, 1.0f / (float)rw, 1.0f / (float)rh);
            s3d_light_uniforms(P, sc, world, a);
            p_glUniform4f(U(P, "uAir"), bright, (float)(g.frame % 36000u) / 60.0f, 0.45f * s->shadow * a, 0.0f);
            p_glUniform3f(U(P, "uLightDir"), L[0], L[1], L[2]);
            p_glUniform1i(U(P, "uLife"), 1);
            bind_tex(1, g.s3.t_life);
            p_glBindFramebuffer(GL_FRAMEBUFFER, g.s3.fbo_lit);
            p_glViewport(0, 0, rw, rh);
            p_glEnable(GL_BLEND);
            p_glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
            p_glBindVertexArray(g.s3.drops_vao);
            p_glBindBuffer(GL_ARRAY_BUFFER, g.s3.drops_vbo);
            p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof *q * (size_t)n), q, GL_STREAM_DRAW);
            p_glDrawArrays(GL_TRIANGLES, 0, n);
            p_glBindVertexArray(g.vao);
            p_glDisable(GL_BLEND);
            prof_mark("s3d_drops");
        }
    }
    /* The world map's sky: clouds, what flies, its shadows, the sun's beams. */
    if (world && a > 0.02f) {
        s3d_view v = s3d_make_view(eye, at, up, fovy, dist, rw, rh);
        static uint8_t forms[64][256];
        float fl[CT_SCENE_MAX_FLYERS][4];
        int n = 0;
        while (n < CT_SCENE_MAX_FLYERS && s3d_flyer_form(n, &forms[0][64 * n], 256, fl[n])) {
            n++;
        }
        if (n) {
            bind_tex(0, g.s3.t_forms);
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 64, GL_RED, GL_UNSIGNED_BYTE, forms);
        }
        float amt = cover_on && user_weather > 0 ? 1.0f : 0.0f, t = eye[1] > 160 ? (eye[1] - 160) / (eye[1] - at[1]) : 0.0f;
        int P = P3_SKY;
        p_glUseProgram(g.prog[P]);
        p_glUniform1i(U(P, "uDepth"), 0);
        p_glUniform1i(U(P, "uCover"), 1);
        p_glUniform1i(U(P, "uForms"), 2);
        p_glUniform1i(U(P, "uMat"), 3);
        bind_tex(0, g.s3.t_depth);
        bind_tex(1, g.s3.t_cover);
        bind_tex(2, g.s3.t_forms);
        bind_tex(3, g.s3.t_mat);
        p_glUniform3f(U(P, "uEye"), eye[0], eye[1], eye[2]);
        p_glUniform3f(U(P, "uRight"), v.right[0], v.right[1], v.right[2]);
        p_glUniform3f(U(P, "uUp"), v.up[0], v.up[1], v.up[2]);
        p_glUniform3f(U(P, "uFwd"), v.fwd[0], v.fwd[1], v.fwd[2]);
        p_glUniform4f(U(P, "uProj"), proj[0], proj[5], dist * 0.15f, dist * 5.0f);
        p_glUniform3f(U(P, "uLightDir"), L[0], L[1], L[2]);
        p_glUniform4f(U(P, "uSheet"), fmodf((float)(g.frame % 3600000u) * -0.045f, 4 * COVER_W), fmodf((float)(g.frame % 3600000u) * -0.012f, 4 * COVER_H),
                      1.0f / (4 * COVER_W), 1.0f / (4 * COVER_H));
        p_glUniform4f(U(P, "uSlab"), 152, 214,   /* (well over twice as high as anything flies) */
                      amt, 0);
        p_glUniform3f(U(P, "uClear"), eye[0] + (at[0] - eye[0]) * t, eye[2] + (at[2] - eye[2]) * t, 0.92f);
        p_glUniform3f(U(P, "uCloudCol"), cover_col[0], cover_col[1], cover_col[2]);
        p_glUniform4f(U(P, "uAir"), bright, (float)(g.frame % 360000u) / 60.0f,
                      sc->mood == CT_MOOD_DAY ? g.s3.rays * a * (0.08f + 0.20f * sc->lift) : 0.0f, a * s->shadow);
        p_glUniform1i(U(P, "uFlyers"), n);
        static const char *const slot[CT_SCENE_MAX_FLYERS] = {"uFlyer[0]", "uFlyer[1]", "uFlyer[2]", "uFlyer[3]"};
        for (int k = 0; k < n; k++)
            p_glUniform4f(U(P, slot[k]), fl[k][0], fl[k][1], fl[k][2], fl[k][3]);
        p_glUniform1f(U(P, "uAspect"), aspect);
        p_glEnable(GL_BLEND);
        p_glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        draw_to(g.s3.fbo_lit, rw, rh);
        p_glDisable(GL_BLEND);
        prof_mark("s3d_sky");
    }
    if (n_air) {   /* (no buffers: weather.vert makes them) */
        s3d_view v = s3d_make_view(eye, at, up, fovy, dist, rw, rh);
        int P = P3_WEATHER;
        float half = dist * tanf(fovy * 0.5f), reach[2] = {half * aspect * 1.45f, half * 1.9f};
        p_glUseProgram(g.prog[P]);
        p_glUniform1i(U(P, "uDepth"), 0);
        p_glUniform1i(U(P, "uShadowMap"), 2);
        bind_tex(0, g.s3.t_depth);
        bind_tex(2, g.s3.t_shadow);
        p_glUniform1i(U(P, "uWet"), 1);
        p_glUniform1i(U(P, "uMat"), 3);
        bind_tex(3, g.s3.t_mat);
        p_glUniform3f(U(P, "uEdge"), world_px / (float)rw, world_px / (float)rh, in_place ? 1.0f : 0.0f);
        p_glUniform1f(U(P, "uLand"), falling(sc) || rain_amt > 0.02f ? 1.0f : 0.0f);
        bind_tex(1, world ? g.s3.t_shore : g.s3.t_flow);
        p_glUniformMatrix4fv(U(P, "uMVP"), 1, GL_FALSE, mvp);
        p_glUniformMatrix4fv(U(P, "uLightMVP"), 1, GL_FALSE, lmvp);
        p_glUniform3f(U(P, "uEye"), eye[0], eye[1], eye[2]);
        p_glUniform3f(U(P, "uFwd"), v.fwd[0], v.fwd[1], v.fwd[2]);
        p_glUniform3f(U(P, "uRight"), v.right[0], v.right[1], v.right[2]);
        p_glUniform3f(U(P, "uUp"), v.up[0], v.up[1], v.up[2]);
        p_glUniform4f(U(P, "uProj"), dist * 0.15f, dist * 5.0f, 1.0f / (float)rw, 1.0f / (float)rh);
        s3d_light_uniforms(P, sc, world, a);
        p_glUniform4f(U(P, "uAir"), bright, 0.0f, 0.45f * s->shadow * a, 0.0f);
        p_glBindFramebuffer(GL_FRAMEBUFFER, g.s3.fbo_lit);
        p_glViewport(0, 0, rw, rh);
        p_glEnable(GL_BLEND);
        p_glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        p_glBindVertexArray(g.vao);
        for (int k = 0; k < n_air; k++)
            weather_draw(&air[k], k, at, reach);
        p_glDisable(GL_BLEND);
        prof_mark("s3d_weather");
    }
    float S[3], struck = !weather_on() ? 0.0f : world ? sc->climate == CT_CLIMATE_RUINED ? lightning(0.8f, S) * a : 0.0f
                                                          : lightning(sc->life & CT_LIFE_STORM ? 1.0f : rain_amt, S) * a;
    strike_[3] = struck;
    for (int k = 0; k < 3 && struck > 0; k++)
        strike_[k] = S[k];
    sound_step(sc, struck);
    float B[3], F[3] = {0.62f, 0.74f, 1.02f}, H[3], bolt = !world && g.s3.fx > 0 ? s3d_bolt_flash(B, H) * a : 0.0f;   /* one close by */
    int near_ = bolt > struck;
    if (near_)
        struck = bolt, memcpy(S, B, sizeof S), memcpy(F, H, sizeof F);
    if (struck > 0.0f) {   /* the shadow map again, from where it strikes: nothing after this needs the sun's */
        s3d_view v = s3d_make_view(eye, at, up, fovy, dist, rw, rh);
        float smvp[16];
        v3_norm(S);
        shadow_matrix(smvp, S, world ? mid : at, R, far_);
        p_glEnable(GL_DEPTH_TEST);
        p_glDepthFunc(GL_LESS);
        p_glDepthMask(1);
        shadow_draw(P3_SHADOW, smvp);
        p_glDisable(GL_DEPTH_TEST);
        int P = P3_FLASH;
        p_glUseProgram(g.prog[P]);
        p_glUniform1i(U(P, "uDepth"), 0);
        p_glUniform1i(U(P, "uShadowMap"), 2);
        bind_tex(0, g.s3.t_depth);
        bind_tex(2, g.s3.t_shadow);
        p_glUniformMatrix4fv(U(P, "uLightMVP"), 1, GL_FALSE, smvp);
        p_glUniform3f(U(P, "uEye"), eye[0], eye[1], eye[2]);
        p_glUniform3f(U(P, "uRight"), v.right[0], v.right[1], v.right[2]);
        p_glUniform3f(U(P, "uUp"), v.up[0], v.up[1], v.up[2]);
        p_glUniform3f(U(P, "uFwd"), v.fwd[0], v.fwd[1], v.fwd[2]);
        p_glUniform3f(U(P, "uLightDir"), S[0], S[1], S[2]);
        p_glUniform4f(U(P, "uProj"), proj[0], proj[5], dist * 0.15f, dist * 5.0f);
        struck *= near_ ? 1.3f : sc->life & CT_LIFE_STORM ? 2.6f : 1.0f;   /* (a night sky takes more) */
        p_glUniform3f(U(P, "uFlash"), F[0] * struck, F[1] * struck, F[2] * struck);
        p_glEnable(GL_BLEND);
        p_glBlendFuncSeparate(GL_DST_COLOR, GL_ONE, GL_ZERO, GL_ONE);
        draw_to(g.s3.fbo_lit, rw, rh);
        p_glDisable(GL_BLEND);
        prof_mark("s3d_flash");
    }

    /* Below a render scale of 1: FSR 1's EASU up to the picture size
       (fsr_easu.frag; FsrEasuCon's con0). The UI then goes on at full
       size; RCAS sharpens in the final pass. */
    g.s3.scaled = rw != pw || rh != ph;
    g.s3.pic_w = pw;
    g.s3.pic_h = ph;
    if (g.s3.scaled) {
        p_glUseProgram(g.prog[P3_EASU]);
        p_glUniform1i(U(P3_EASU, "uSrc"), 0);
        p_glUniform1i(U(P3_EASU, "uSrcMat"), 1);
        p_glUniform1i(U(P3_EASU, "uAoTex"), 2);
        p_glUniform1f(U(P3_EASU, "uAo"), ao_amt);
        bind_tex(0, g.s3.t_color);
        bind_tex(1, g.s3.t_mat);
        bind_tex(2, g.s3.ao[0].tex ? g.s3.ao[0].tex : g.t_mat);
        float sx = (float)rw / (float)pw, sy = (float)rh / (float)ph;
        p_glUniform4f(U(P3_EASU, "uCon0"), sx, sy, 0.5f * sx - 0.5f, 0.5f * sy - 0.5f);
        draw_to(g.s3.fbo_up, pw, ph);
        prof_mark("s3d_easu");
    } else {
        p_glBindFramebuffer(GL_FRAMEBUFFER, g.s3.fbo);
        p_glViewport(0, 0, pw, ph);
    }

    int flats = 0;
    unsigned spell = 0;
    for (int k = 0; boxes && k < SCHED_WIDTH * SCHED_HEIGHT; k++) {
        flats |= boxes[k] == 3;
        spell |= boxes[k] >= 4 ? 1u << (boxes[k] & 15) : 0;
    }
    for (int part = 4; part < 16; part++) {   /* as large as, and where, the fighter it is on is seen from here */
        if (!(spell >> part & 1))
            continue;
        int who = part - 4, one = part < 15 && who < sc->n_objects;   /* (15: about the middle of them all) */
        int x0 = one ? sc->object[who].x - (int)sc->camera_x : 128, y0 = one ? sc->object[who].y - (int)sc->camera_y : 140;
        float up = one ? s3d_ground(sc, who) : floor_y;
        float x = (float)(sc->camera_x + x0), z = (float)(sc->camera_y + y0) + up, X[2], Y = 0;
        for (int k = 0; k < 2; k++, x += 16) {
            float q = mvp[3] * x + mvp[7] * up + mvp[11] * z + mvp[15];
            X[k] = 0.5f + 0.5f * (mvp[0] * x + mvp[4] * up + mvp[8] * z + mvp[12]) / q;
            Y = 0.5f + 0.5f * (mvp[1] * x + mvp[5] * up + mvp[9] * z + mvp[13]) / q;
        }
        float px = (X[1] - X[0]) / 16.0f, py = px * (float)pw / (float)ph;   /* a console pixel, of the picture */
        float mid[2] = {X[0] + (128.0f - (float)x0) * px, Y + (112.0f - (float)y0) * py};
        if (sc->vista) {   /* as large as on the console, its left half at the picture's left side */
            px = (float)ui_w / (float)pw / 256.0f, py = 1 / 224.0f;
            mid[0] = part == 4 ? 128 * px : 1 - 128 * px, mid[1] = 0.5f;
        }
        p_glUseProgram(g.prog[P3_UI]);
        p_glUniform1i(U(P3_UI, "uColor"), 0);
        p_glUniform1i(U(P3_UI, "uLayer"), 1);
        p_glUniform1i(U(P3_UI, "uBox"), 2);
        p_glUniform1i(U(P3_UI, "uOnly"), part);
        p_glUniform4f(U(P3_UI, "uFx"), mid[0], mid[1], 256.0f * px, 224.0f * py);
        p_glUniform1i(U(P3_UI, "uEncode"), g.s3.scaled);
        bind_tex(0, g.t_color);
        bind_tex(1, g.t_layer);
        bind_tex(2, g.s3.t_box);
        p_glViewport(0, 0, pw, ph);
        if ((bolt_pic && part == whole_part) || (spell_pic && (part == whole_part || whole_part == 31)))     /* (lightning: strokes of their own) */
            continue;
        if (whole_px && (sc->vista || part == whole_part)) {
            static GLuint t;
            enum { TW = 2 * SCHED_WIDTH, TH = 2 * SCHED_HEIGHT };
            if (!t)
                t = make_tex(TW, TH, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
            bind_tex(0, t);
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, TW, TH, GL_RGBA, GL_UNSIGNED_BYTE, whole_px);
            p_glUniform1i(U(P3_UI, "uOnly"), !sc->vista ? 16 : part == 4 ? 17 : 18);
            p_glUniform4f(U(P3_UI, "uFx"), mid[0], mid[1], 512.0f * px, 448.0f * py);
        }
        p_glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    if (ui_mode && !flats)   /* the overlay draws it */
        return 0;
    /* The UI, flat on top, at the picture's size. */
    p_glUseProgram(g.prog[P3_UI]);
    p_glUniform1i(U(P3_UI, "uColor"), 0);
    p_glUniform1i(U(P3_UI, "uLayer"), 1);
    p_glUniform1i(U(P3_UI, "uUiZ"), world ? -1 : ui_z);   /* the world map's BG3 is clouds */
    p_glUniform1i(U(P3_UI, "uOnly"), ui_mode != 0);
    p_glUniform1i(U(P3_UI, "uEncode"), g.s3.scaled);
    p_glUniform1i(U(P3_UI, "uBox"), 2);
    bind_tex(0, g.t_color);
    bind_tex(1, g.t_layer);
    bind_tex(2, g.s3.t_box);
    p_glViewport(ui_x, 0, ui_w, ph);
    p_glDrawArrays(GL_TRIANGLES, 0, 3);
    return 0;
}

void hd2d_render(const uint8_t *bgrx, const uint8_t *layers, const uint8_t *behind,
                 const uint8_t *behind_layers, const sched_ppu_state *st, int ow, int oh,
                 int offscreen)
{
    if (!g.ready || ow < 8 || oh < 8)
        return;
    /* The profile's own readback goes before the clock starts. */
    prof.slot = (prof.slot + 1) % PROF_RING;
    prof_flush(prof.slot);
    uint64_t t0 = 0;
    if (timing) {
        p_glFinish();
        t0 = SDL_GetPerformanceCounter();
    }
    uint64_t tc = SDL_GetPerformanceCounter();
    const settings *s = &presets[cur_preset];
    if (s->scene3d)
        bgrx = subtitle(bgrx, &layers);
    /* The 3D diorama where the preset has it and the game says this is a
       map view; else the 2D path; both while crossfading. Fading out with
       no scene left (a battle starting), the last 3D frame stays. */
    const ct_scene *sc = g.s3.scene;
    math_st = st;
    if (sc)
        wash_update(sc, st);
    int want3 = s->scene3d && g.s3.ok && sc &&
                (sc->mode == CT_SCENE_FIELD || sc->mode == CT_SCENE_WORLD) && sc->vram &&
                !(st && st->mode == 7) &&
                /* the map's layers (BG1, BG2) on neither screen: the
                   console shows something else over a loaded map (a
                   black screen with text), so the 3D view would show a
                   map nobody sees */
                !(st && !((st->main_enabled | st->sub_enabled) & 3));
    /* Between a fight and the map, and while a map loads, the game describes
       no scene, or not yet the one on the screen. The console's picture
       stands still then: so does the last one in 3D, while it does. */
    static uint8_t last_px[SCHED_WIDTH * SCHED_HEIGHT / 89 + 1][3];
    static int last_3d;
    int hold = 0;
    if (want3 || last_3d) {
        int n = 0, moved = 0, lit = 0;
        for (int k = 0; k < SCHED_WIDTH * SCHED_HEIGHT; k += 89, n++) {
            const uint8_t *p = bgrx + 4 * k;
            uint8_t *q = last_px[n];
            lit += p[0] + p[1] + p[2] > 24;
            moved += abs(p[0] - q[0]) + abs(p[1] - q[1]) + abs(p[2] - q[2]) > 24;
            if (want3)
                memcpy(q, p, 3);
        }
        /* (A card with a few words on black isn't the black picture before it.) */
        hold = !want3 && s->scene3d && last_3d && moved * 25 < n && lit * 20 > n && !(st && st->mode == 7) &&
               st && st->brightness > 0 && (st->main_enabled | st->sub_enabled) & 3;
        last_3d = want3 || hold;
    }
    /* How the console shows a room's third layer: 0 not, 1 as it is, 2 half
       and half, 3 added, 4 taken away. */
    fog_mode = fog_main = 0;
    flat_pic = st && (st->mode == 7 || st->mode == 2);
    mix_mode = 0;
    veil[0] = veil[1] = 1;
    if (st && !fog_main && st->sub_enabled & 4 && st->math_enabled & 3) {
        veil[0] = st->math_enabled & 1;
        veil[1] = st->math_enabled >> 1 & 1;
    }
    if (st && sc && sc->mode == CT_SCENE_FIELD && st->mode == 1 && (st->main_enabled & 1) && (st->sub_enabled & 2) &&
        (st->math_enabled & 1) && st->add_subscreen)
        mix_mode = st->subtract_color ? 4 : st->half_color ? 2 : 3;
    if (st && sc && sc->mode == CT_SCENE_FIELD && st->mode == 1) {
        /* (on both screens: the front two lie over it on the one, what is
           added to them from the other is what one sees of it) */
        int added = (st->sub_enabled & 4) && (st->math_enabled & 3) && st->add_subscreen;
        if (st->main_enabled & 4 && !added) {
            fog_main = 1;
            fog_mode = !(st->math_enabled & 4) || !st->add_subscreen ? 1
                       : st->half_color ? 2 : st->subtract_color ? 1 : 3;
        } else if (added)
            fog_mode = st->subtract_color ? 4 : st->half_color ? 2 : 3;
    }
    /* A text box takes the third layer's place on the console: the light or
       the fog it had goes out while someone talks, and comes back after.
       Here both fit: it stays, until it has been off a while with no box. */
    {
        static int held, held_main, off;
        fog_held = 0;
        static uint32_t held_map = ~0u;
        int talk = 0;
        for (int k = 0; boxes && k < SCHED_WIDTH * SCHED_HEIGHT && !talk; k += 5)
            talk = boxes[k] == 1;
        talking = talk;
        if (!sc || sc->mode != CT_SCENE_FIELD || sc->map_id != held_map) {
            held_map = sc && sc->mode == CT_SCENE_FIELD ? sc->map_id : ~0u;
            held = 0;
        }
        if (sc && sc->battle) {   /* (there that layer is the fight's bar) */
            held = 0;
        } else if (fog_mode) {
            held = fog_mode;
            held_main = fog_main;
            off = 0;
        } else if (held && (talk || ++off < 90)) {
            off = talk ? 0 : off;
            fog_mode = held;
            fog_main = held_main;
            fog_held = 1;
        } else {
            held = 0;
        }
    }
    /* In a wide view a page has the whole screen behind it at once; else it eases in. */
    g.page_amt = ui_mode == 2 ? (offscreen || aspect_mode == HD2D_ASPECT_WIDE ? 1.0f : fminf(g.page_amt + 0.12f, 1.0f))
                              : want3 && !sc->battle && st && st->brightness < 15 ? 0.0f : fmaxf(g.page_amt - 0.12f, 0.0f);
    wide_now = aspect_mode == HD2D_ASPECT_WIDE && (want3 || hold);
    int px, py, pw, ph;
    picture_rect(ow, oh, &px, &py, &pw, &ph);
    if (resize(ow, oh, pw, ph))
        return;
    g.frame++;

    int ui_z;
    float ui_frac, field_frac, focus_target, mean_luma;
    analyze(bgrx, layers, st, &ui_z, &ui_frac, &field_frac, &focus_target, &mean_luma);
    prof.analyze_ms[prof.slot] = ms_since(tc);
    /* Point lights matter in the dark: full below 0.18 mean brightness,
       gone above 0.42 (daylight). */
    float dark_target = mean_luma < 0.18f ? 1.0f : mean_luma > 0.42f ? 0.0f
                                                 : (0.42f - mean_luma) / 0.24f;
    dark_amt += (dark_target - dark_amt) * 0.1f;
    g.focus_y += (focus_target - g.focus_y) * 0.08f;
    /* Menus and full-screen text: ease the scene effects off. */
    float scene_amt = ui_frac > 0.3f ? 0.0f : ui_frac > 0.15f ? (0.3f - ui_frac) / 0.15f : 1.0f;
    /* (a room's fog or clouds on the third layer are no menu, nor the haze over a world map) */
    if (want3 && (fog_mode || sc->mode == CT_SCENE_WORLD) && ui_mode != 2)
        scene_amt = 1.0f;
    if (st && st->mode == 7)
        ui_z = -1;
    /* Tilt-shift only where there is a scene to look down on: none on
       title cards and black-backed screens, full from 45% ground up. */
    float field_target = field_frac < 0.2f ? 0.0f : field_frac > 0.45f ? 1.0f
                                                   : (field_frac - 0.2f) / 0.25f;
    field_amt += (field_target - field_amt) * 0.1f;

    p_glDisable(GL_DEPTH_TEST);
    p_glDisable(GL_BLEND);
    p_glDisable(GL_SCISSOR_TEST);
    p_glBindVertexArray(g.vao);

    /* Uploads. */
    uint64_t tu = SDL_GetPerformanceCounter();
    prof_mark("start");
    bind_tex(0, g.t_color);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE,
                      bgrx);
    bind_tex(1, g.t_layer);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCHED_WIDTH, SCHED_HEIGHT, GL_RED_INTEGER,
                      GL_UNSIGNED_BYTE, layers);
    /* Without the behind G-buffer the front layer stands in for it: the
       planes then match the old single-plane depth of field, and the
       tilt is off (it would have nothing to reveal). */
    int have_behind = behind && behind_layers;
    bind_tex(3, g.t_behind);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE,
                      have_behind ? behind : bgrx);
    bind_tex(4, g.t_blayer);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCHED_WIDTH, SCHED_HEIGHT, GL_RED_INTEGER,
                      GL_UNSIGNED_BYTE, have_behind ? behind_layers : layers);
    /* port: the asset pack's per-pixel map, when there is one */
    g.pack_on = g.pack_entries > 0 && g.pack_map != NULL;
    if (g.pack_on) {
        bind_tex(5, g.t_pack_map);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCHED_WIDTH, SCHED_HEIGHT, GL_RGBA_INTEGER,
                          GL_UNSIGNED_SHORT, g.pack_map);
        g.pack_have_behind = have_behind;
    }
    prof.upload_ms[prof.slot] = ms_since(tu);
    prof_mark("texup");

    /* 0: light sources -> blurred light map. */
    p_glUseProgram(g.prog[P_EMIT]);
    p_glUniform1i(U(P_EMIT, "uColor"), 0);
    p_glUniform1i(U(P_EMIT, "uLayer"), 1);
    p_glUniform1i(U(P_EMIT, "uUiZ"), ui_z);
    p_glUniform1f(U(P_EMIT, "uThreshold"), 0.66f);
    draw_to(g.emit[0].fbo, g.emit[0].w, g.emit[0].h);
    gauss(&g.emit[0], &g.emit[1], &g.emit[0]);
    gauss(&g.emit[0], &g.emit[1], &g.emit[0]);
    prof_mark("emit");
    bind_tex(0, g.t_color);
    bind_tex(1, g.t_layer);

    if (!s->scene3d || (!want3 && !hold && (g.s3.pic_w != pw || g.s3.pic_h != ph)))
        g.s3.amt = 0.0f;
    else if (aspect_mode == HD2D_ASPECT_WIDE)
        g.s3.amt = want3 || hold ? 1.0f : 0.0f;   /* two shapes of picture: no crossfade */
    else
        g.s3.amt = want3 || hold ? fminf(g.s3.amt + S3D_FADE_STEP, 1.0f)
                         : fmaxf(g.s3.amt - S3D_FADE_STEP, 0.0f);
    float amt3 = g.s3.amt;

    if (amt3 < 1.0f) {
        if (boxes && g.s3.t_box) {
            bind_tex(5, g.s3.t_box);
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCHED_WIDTH, SCHED_HEIGHT, GL_RED_INTEGER,
                              GL_UNSIGNED_BYTE, boxes);
            box_set = 1;
            bind_tex(0, g.t_color);
        }
        light_pass(s, ui_z, scene_amt);
    }

    /* The on-screen message (5 draws it). */
    float osd_alpha = 0.0f;
    if (g.osd_frames > 0) {
        if (g.osd_dirty)
            osd_upload();
        osd_alpha = g.osd_frames < 20 ? g.osd_frames / 20.0f : 1.0f;
        if (!offscreen)
            g.osd_frames--;   /* screenshots don't use up the message's time */
    }

    if (amt3 < 1.0f) {
        /* 2: the upscale into two planes, with the tilt: worked out in the
           passes that read the picture (bind_picture). */
        float tilt = have_behind ? s->tilt * scene_amt * field_amt : 0.0f;
        /* Depth of field settings, shared by passes 3 and 5. */
        float dof_tilt = s->dof_tilt * scene_amt * field_amt;
        float dof_depth = s->dof_depth * scene_amt * field_amt;
        post(s, px, py, pw, ph, ow, oh, offscreen, tilt, dof_tilt, dof_depth, osd_alpha, 0, 0.0f);
    }
    if (amt3 > 0.0f) {
        if (want3)
            s3d_box_mask(sc, bgrx, layers, ui_z);
        if (want3 && s3d_render(sc, s, pw, ph, ui_z, scene_amt))
            g.s3.amt = 0.0f;   /* no target: the 2D path from the next frame */
        else
            /* Real depth now: the tilt-shift band only a little, the depth
               term doing most of the blur. */
            post(s, px, py, pw, ph, ow, oh, offscreen, 0.0f, s->dof_tilt * 0.25f * scene_amt,
                 0.9f * scene_amt, osd_alpha, 1, amt3);
    }
    /* Keep the scene as it was at full brightness, small. */
    if (want3 && ui_mode != 2 && (sc->battle || (st && st->brightness == 15)) && g.soft[0].tex && (ui_mode || !(g.frame & 7))) {
        if (g.held.w != g.soft[0].w || g.held.h != g.soft[0].h || !g.held.tex)
            g.have_held = !target_make(&g.held, g.soft[0].w, g.soft[0].h, 1);
        if (g.held.tex) {
            p_glUseProgram(g.prog[P3_ADD]);
            p_glUniform1i(U(P3_ADD, "uSrc"), 0);
            p_glUniform1i(U(P3_ADD, "uMat"), 1);
            bind_tex(1, g.t_mat);
            p_glUniform3f(U(P3_ADD, "uEdge"), 0.0f, 0.0f, 0.0f);
            p_glUniform1f(U(P3_ADD, "uActors"), 1.0f);
            bind_tex(0, g.soft[0].tex);
            draw_to(g.held.fbo, g.held.w, g.held.h);
            g.have_held = 1;
        }
    }
    prof.frame[prof.slot] = g.frame;
    prof.submit_ms[prof.slot] = ms_since(tc);

    if (timing) {
        p_glFinish();
        last_ms = ms_since(t0);
    }
    prof.total_ms[prof.slot] = timing ? last_ms : 0.0;

    /* CT_HD2D_GLERR=1: report GL errors a lenient driver lets through
       (a strict one, NVIDIA's for example, may drop the draw). */
    static int check = -1, reported;
    if (check < 0) {
        const char *e = getenv("CT_HD2D_GLERR");
        check = e && *e && *e != '0';
    }
    if (check)
        for (GLenum err; reported < 20 && (err = p_glGetError()) != GL_NO_ERROR; reported++)
            fprintf(stderr, "hd2d: GL error 0x%x after frame %u\n", err, g.frame);
}

int hd2d_read(uint8_t *bgrx, int ow, int oh)
{
    if (!g.ready || ow != g.out_w || oh != g.out_h)
        return -1;
    uint8_t *rgba = malloc((size_t)ow * oh * 4);
    if (!rgba)
        return -1;
    p_glBindFramebuffer(GL_FRAMEBUFFER, g.out.fbo);
    p_glReadPixels(0, 0, ow, oh, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    /* The offscreen target is in picture order already (row 0 = top). */
    for (size_t k = 0; k < (size_t)ow * oh; k++) {
        bgrx[k * 4 + 0] = rgba[k * 4 + 2];
        bgrx[k * 4 + 1] = rgba[k * 4 + 1];
        bgrx[k * 4 + 2] = rgba[k * 4 + 0];
        bgrx[k * 4 + 3] = 0;
    }
    free(rgba);
    return p_glGetError() == GL_NO_ERROR ? 0 : -1;
}
