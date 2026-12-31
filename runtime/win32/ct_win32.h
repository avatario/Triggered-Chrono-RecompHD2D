/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Windows (MinGW-w64, UCRT) stand-ins for the POSIX calls this code uses.
 * Force-included in every file by the WIN32 part of CMakeLists.txt. */
#ifndef CT_WIN32_H
#define CT_WIN32_H
#ifdef _WIN32

#include <direct.h>
#include <errno.h>
#include <io.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif
int ct_win_mkdir(const char *path);
int ct_win_rename(const char *from, const char *to);
char *ct_win_realpath(const char *path, char *out);
void ct_win_sleep_ns(uint64_t ns);
/* longjmp that may leave a coroutine for the main stack: puts back the stack
   bounds Windows keeps for the thread (compat/ucontext_win64.c). */
__attribute__((noreturn)) void ct_win_longjmp(jmp_buf b, int v);
#define ct_longjmp ct_win_longjmp
int ct_win_sh(const char *cmd);   /* the tests' system(): Git's sh */
#ifdef __cplusplus
}
#endif

#ifndef __cplusplus
#define mkdir(p, mode) ct_win_mkdir(p)
#define rename(a, b) ct_win_rename(a, b)     /* replaces an existing file */
#define realpath(p, out) ct_win_realpath(p, out)
#define setenv(n, v, o) ((o) || !getenv(n) ? _putenv_s((n), (v)) : 0)
#define unsetenv(n) _putenv_s((n), "")
#define fsync(fd) _commit(fd)
#define localtime_r(t, tm) (localtime_s((tm), (t)) ? NULL : (tm))
#endif

#endif
#endif
