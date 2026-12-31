/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ct_win32.h's functions, and the <dlfcn.h> beside it. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fcntl.h>

#include "dlfcn.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#endif

/* Files are bytes everywhere, as on POSIX: no CR LF translation in fopen
   and open (saves, states and the replays' hashes would be damaged). */
__attribute__((constructor)) static void binary_files(void) { _set_fmode(_O_BINARY); }

/* The main thread's stack, from before any coroutine. */
static uintptr_t main_base, main_low;
__attribute__((constructor)) static void main_stack(void)
{
    main_base = __readgsqword(0x8);
    main_low = __readgsqword(0x1478);
}

void ct_win_longjmp(jmp_buf b, int v)
{
    uintptr_t sp = (uintptr_t)((_JUMP_BUFFER *)b)->Rsp;
    uintptr_t base = __readgsqword(0x8), low = __readgsqword(0x1478);
    if ((sp < low || sp >= base) && sp >= main_low && sp < main_base) {
        /* The stack limit is its lowest committed page above the guard. */
        MEMORY_BASIC_INFORMATION m;
        uintptr_t p = main_low;
        while (p < sp && VirtualQuery((void *)p, &m, sizeof m) &&
               (m.State != MEM_COMMIT || (m.Protect & PAGE_GUARD)))
            p = (uintptr_t)m.BaseAddress + m.RegionSize;
        __writegsqword(0x8, main_base);
        __writegsqword(0x10, p);
        __writegsqword(0x1478, main_low);
    }
    longjmp(b, v);
}

int ct_win_mkdir(const char *path)
{
    if (!_mkdir(path))
        return 0;
    int e = errno;   /* "C:" and the like give EACCES, not EEXIST */
    DWORD a = GetFileAttributesA(path);
    errno = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) ? EEXIST : e;
    return -1;
}

int ct_win_rename(const char *from, const char *to)
{
    if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 0;
    DWORD e = GetLastError();
    errno = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? ENOENT : EACCES;
    return -1;
}

/* An existing path, absolute, with '/'. */
char *ct_win_realpath(const char *path, char *out)
{
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
        errno = ENOENT;
        return NULL;
    }
    char *r = _fullpath(out, path, 4096);
    for (char *s = r; s && *s; s++)
        if (*s == '\\')
            *s = '/';
    return r;
}

void ct_win_sleep_ns(uint64_t ns)
{
    static HANDLE t;
    static int tried;
    if (!tried) {
        tried = 1;
        t = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                   TIMER_ALL_ACCESS);
    }
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)(ns / 100);
    if (!due.QuadPart)
        return;
    if (t && SetWaitableTimer(t, &due, 0, NULL, NULL, FALSE))
        WaitForSingleObject(t, INFINITE);
    else
        Sleep((DWORD)(ns / 1000000));
}

int ct_win_sh(const char *cmd)
{
    char line[8192];
    snprintf(line, sizeof line, "sh -c \"%s\"", cmd);
    return system(line);
}

static DWORD dl_err;
void *dlopen(const char *path, int flags)
{
    (void)flags;
    HMODULE h = LoadLibraryA(path);
    dl_err = h ? 0 : GetLastError();
    return (void *)h;
}
void *dlsym(void *lib, const char *name)
{
    FARPROC p = GetProcAddress((HMODULE)lib, name);
    void *r;
    memcpy(&r, &p, sizeof r);
    return r;
}
int dlclose(void *lib) { return !FreeLibrary((HMODULE)lib); }
char *dlerror(void)
{
    static char msg[64];
    snprintf(msg, sizeof msg, "LoadLibrary failed (error %lu)", (unsigned long)dl_err);
    return msg;
}
