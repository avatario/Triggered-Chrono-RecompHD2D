/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * port: every program compiled before the game starts, once. The driver's
 * finished programs are kept in a file; the next start loads them. Another
 * driver version, another GPU or a changed shader makes the file's programs
 * unknown: then they are all compiled again, with a picture of how far it
 * is. Included by hd2d.c, whose GL functions it uses.
 *
 * File: "CTSH", version, a hash of the driver's three strings, then per
 * program: hash of its sources, format, length, bytes. A file that isn't
 * whole is ignored. */
#define GL_NUM_PROGRAM_BINARY_FORMATS 0x87FE
#define GL_PROGRAM_BINARY_LENGTH      0x8741
#define GL_PROGRAM_BINARY_HINT        0x8257

#define GL_SCISSOR_TEST_              0x0C11

enum { SHC_MAX = 64, SHC_VERSION = 1, SHC_LARGEST = 16 << 20 };
typedef struct { uint64_t key; uint32_t format, len; uint8_t *data; int used; } shc_entry;
static struct {
    void (*get)(GLuint, GLsizei, GLsizei *, GLenum *, void *);
    void (*put)(GLuint, GLenum, const void *, GLsizei);
    void (*hint)(GLuint, GLenum, GLint);
    void (*uniform)(GLuint, GLuint, GLsizei, GLsizei *, GLint *, GLenum *, GLchar *);
    void (*value)(GLuint, GLint, GLint *);
    void (*scissor)(GLint, GLint, GLsizei, GLsizei);
    char *path;
    uint64_t driver;
    shc_entry e[SHC_MAX];
    int n, on, dirty, done, total, compiled;
    uint32_t start, shown;
} shc;

static uint64_t shc_hash(uint64_t h, const char *s)
{
    for (; s && *s; s++)
        h = (h ^ (uint8_t)*s) * 1099511628211ull;
    return (h ^ 0xFF) * 1099511628211ull;   /* (where one text ends) */
}

static void shc_clear(void)
{
    for (int k = 0; k < shc.n; k++)
        free(shc.e[k].data);
    shc.n = 0;
}

static void shc_read(void)
{
    FILE *f = shc.path ? fopen(shc.path, "rb") : NULL;
    if (!f)
        return;
    char magic[4];
    uint32_t version = 0, n = 0;
    uint64_t driver = 0;
    int ok = fread(magic, 4, 1, f) == 1 && !memcmp(magic, "CTSH", 4) &&
             fread(&version, 4, 1, f) == 1 && version == SHC_VERSION &&
             fread(&driver, 8, 1, f) == 1 && fread(&n, 4, 1, f) == 1 && n <= SHC_MAX;
    if (ok && driver != shc.driver) {
        fprintf(stderr, "hd2d: another graphics driver than last time: compiling its shaders\n");
        ok = 0;
        n = 0;
    }
    for (uint32_t k = 0; ok && k < n; k++) {
        shc_entry e = {0};
        ok = fread(&e.key, 8, 1, f) == 1 && fread(&e.format, 4, 1, f) == 1 &&
             fread(&e.len, 4, 1, f) == 1 && e.len && e.len <= SHC_LARGEST &&
             (e.data = malloc(e.len)) != NULL && fread(e.data, e.len, 1, f) == 1;
        if (ok)
            shc.e[shc.n++] = e;
        else
            free(e.data);
    }
    fclose(f);
}

static void shc_write(void)
{
    if (!shc.on || !shc.dirty || !shc.path)
        return;
    shc.dirty = 0;
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s.%08x", shc.path, (unsigned)SDL_GetPerformanceCounter());
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return;
    uint32_t version = SHC_VERSION, n = 0;
    for (int k = 0; k < shc.n; k++)
        n += (uint32_t)shc.e[k].used;
    int ok = fwrite("CTSH", 4, 1, f) == 1 && fwrite(&version, 4, 1, f) == 1 &&
             fwrite(&shc.driver, 8, 1, f) == 1 && fwrite(&n, 4, 1, f) == 1;
    for (int k = 0; ok && k < shc.n; k++)
        if (shc.e[k].used)
            ok = fwrite(&shc.e[k].key, 8, 1, f) == 1 && fwrite(&shc.e[k].format, 4, 1, f) == 1 &&
                 fwrite(&shc.e[k].len, 4, 1, f) == 1 && fwrite(shc.e[k].data, shc.e[k].len, 1, f) == 1;
    ok &= !fclose(f);
    if (ok) {
        remove(shc.path);   /* (Windows' rename doesn't replace) */
        ok = !rename(tmp, shc.path);
    }
    if (!ok)
        remove(tmp);
}

/* total: how many programs hd2d.c has, for the bar. */
static void shc_init(int total)
{
    char *path = shc.path;
    shc_clear();
    memset(&shc, 0, sizeof shc);
    shc.path = path;
    shc.total = total;
    shc.start = SDL_GetTicks();
    const char *off = getenv("CT_HD2D_SHADER_CACHE");
    void *a = SDL_GL_GetProcAddress("glGetProgramBinary"), *b = SDL_GL_GetProcAddress("glProgramBinary"),
         *c = SDL_GL_GetProcAddress("glProgramParameteri"), *d = SDL_GL_GetProcAddress("glScissor");
    void *u = SDL_GL_GetProcAddress("glGetActiveUniform"), *v = SDL_GL_GetProcAddress("glGetUniformiv");
    memcpy(&shc.uniform, &u, sizeof u);
    memcpy(&shc.value, &v, sizeof v);
    memcpy(&shc.get, &a, sizeof a);
    memcpy(&shc.put, &b, sizeof b);
    memcpy(&shc.hint, &c, sizeof c);
    memcpy(&shc.scissor, &d, sizeof d);
    GLint formats = 0;
    if (a && b && c)
        p_glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
    p_glGetError();
    shc.on = formats > 0 && !(off && *off == '0');
    shc.driver = 14695981039346656037ull;
    shc.driver = shc_hash(shc.driver, (const char *)p_glGetString(GL_VENDOR));
    shc.driver = shc_hash(shc.driver, (const char *)p_glGetString(GL_RENDERER));
    shc.driver = shc_hash(shc.driver, (const char *)p_glGetString(GL_VERSION));
    if (shc.on)
        shc_read();
}

static uint64_t shc_key(const char *vert, const char *lib, const char *frag)
{
    return shc_hash(shc_hash(shc_hash(shc.driver, vert), lib ? lib : ""), frag);
}

/* The kept program, or 0. */
static GLuint shc_get(uint64_t key)
{
    for (int k = 0; shc.on && k < shc.n; k++)
        if (shc.e[k].key == key) {
            GLuint p = p_glCreateProgram();
            GLint ok = 0;
            shc.put(p, shc.e[k].format, shc.e[k].data, (GLsizei)shc.e[k].len);
            p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
            p_glGetError();
            if (ok) {
                shc.e[k].used = 1;
                return p;
            }
            p_glDeleteProgram(p);
            free(shc.e[k].data);
            shc.e[k] = shc.e[--shc.n];
            return 0;
        }
    return 0;
}

static void shc_keep(uint64_t key, GLuint p)
{
    GLint len = 0;
    shc.compiled++;
    if (!shc.on || shc.n >= SHC_MAX)
        return;
    p_glGetProgramiv(p, GL_PROGRAM_BINARY_LENGTH, &len);
    if (len <= 0 || len > SHC_LARGEST)
        return;
    shc_entry e = {.key = key, .data = malloc((size_t)len), .used = 1};
    GLsizei got = 0;
    GLenum format = 0;
    if (e.data)
        shc.get(p, len, &got, &format, e.data);
    if (p_glGetError() != GL_NO_ERROR || got <= 0) {
        free(e.data);
        return;
    }
    e.format = format;
    e.len = (uint32_t)got;
    shc.e[shc.n++] = e;
    shc.dirty = 1;
}

/* The window while programs compile: a line of text and a bar, drawn with
   clears alone (no program to draw with yet). */
static void shc_fill(int x, int y, int w, int h, float r, float gr, float b)
{
    if (w <= 0 || h <= 0)
        return;
    shc.scissor(x, y, w, h);
    p_glClearColor(r, gr, b, 1.0f);
    p_glClear(GL_COLOR_BUFFER_BIT);
}

static void shc_progress(void)
{
    SDL_Window *win = SDL_GL_GetCurrentWindow();
    uint32_t now = SDL_GetTicks();
    /* (nothing for a start that takes no time; then 20 pictures a second) */
    if (!win || !shc.scissor || now - shc.start < 150 || (shc.shown && now - shc.shown < 50))
        return;
    shc.shown = now | 1;
    int w, h, mw = 0, mh = 0;
    SDL_GL_GetDrawableSize(win, &w, &h);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    p_glEnable(GL_SCISSOR_TEST_);
    shc_fill(0, 0, w, h, 0.027f, 0.031f, 0.047f);
    static uint8_t *mask;
    static int tw, th;
    if (!mask && osd_text_mask("Preparing shaders", &mask, &tw, &th))
        mask = NULL;
    mw = tw / OSD_OS;
    mh = th / OSD_OS;
    int u = h / 200 < 1 ? 1 : h / 200, x0 = (w - mw * u) / 2, y0 = h / 2 + 4 * u;
    for (int y = 0; mask && y < mh; y++)
        for (int x = 0, run; x < mw; x += run + 1) {
            for (run = 0; x + run < mw && mask[(y * OSD_OS + OSD_OS / 2) * tw + (x + run) * OSD_OS + OSD_OS / 2] > 127;)
                run++;
            shc_fill(x0 + x * u, y0 + (mh - 1 - y) * u, run * u, u, 0.93f, 0.91f, 0.85f);
        }
    int bw = w / 3, bx = (w - bw) / 2, bh = 3 * u, by = h / 2 - 6 * u;
    int full = shc.total ? bw * (shc.done < shc.total ? shc.done : shc.total) / shc.total : 0;
    shc_fill(bx, by, bw, bh, 0.13f, 0.14f, 0.18f);
    shc_fill(bx, by, full, bh, 0.89f, 0.74f, 0.42f);
    p_glDisable(GL_SCISSOR_TEST_);
    SDL_GL_SwapWindow(win);
    SDL_PumpEvents();
}
