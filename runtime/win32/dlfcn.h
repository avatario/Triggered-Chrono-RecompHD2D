/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CT_WIN32_DLFCN_H
#define CT_WIN32_DLFCN_H
#define RTLD_NOW 0
#define RTLD_LAZY 0
#define RTLD_LOCAL 0
#define RTLD_GLOBAL 0
#ifdef __cplusplus
extern "C" {
#endif
void *dlopen(const char *path, int flags);
void *dlsym(void *lib, const char *name);
int dlclose(void *lib);
char *dlerror(void);
#ifdef __cplusplus
}
#endif
#endif
