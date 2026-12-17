/* SPDX-License-Identifier: MPL-2.0
 * SPDX-FileCopyrightText: 2026 Martin Dolez
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy
 * of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */
/* Loading shared libraries, finding folders and listing them, per platform (plugin_os.h). */

#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif
#endif

#include "plugin_os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ends_with(const char *s, const char *suffix)
{
    const size_t n = strlen(s), m = strlen(suffix);
    return n > m && strcmp(s + n - m, suffix) == 0;
}

static int is_library_name(const char *name)
{
    if (name[0] == '.')
        return 0;
#if defined(_WIN32)
    return ends_with(name, ".dll") || ends_with(name, ".DLL");
#elif defined(__APPLE__)
    return ends_with(name, ".dylib") || ends_with(name, ".so");
#else
    return ends_with(name, ".so");
#endif
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* Sorted, so the order of loading does not depend on the file system. */
static void each_sorted(char **names, size_t n, const char *dir, char sep,
                        void (*fn)(void *user, const char *path), void *user)
{
    qsort(names, n, sizeof *names, cmp_str);
    for (size_t i = 0; i < n; i++) {
        const size_t len = strlen(dir) + 1 + strlen(names[i]) + 1;
        char *path = malloc(len);
        if (path) {
            snprintf(path, len, "%s%c%s", dir, sep, names[i]);
            fn(user, path);
            free(path);
        }
        free(names[i]);
    }
    free(names);
}

static int push_name(char ***names, size_t *n, size_t *cap, const char *name)
{
    if (*n == *cap) {
        const size_t c = *cap ? *cap * 2 : 8;
        char **p = realloc(*names, c * sizeof *p);
        if (!p)
            return -1;
        *names = p;
        *cap = c;
    }
    const size_t len = strlen(name) + 1;
    char *copy = malloc(len);
    if (!copy)
        return -1;
    memcpy(copy, name, len);
    (*names)[(*n)++] = copy;
    return 0;
}

#if defined(__EMSCRIPTEN__)

int lmb_os_can_load(void) { return 0; }
void *lmb_os_dl_open(const char *path) { (void)path; return NULL; }
void *lmb_os_dl_sym(void *handle, const char *name) { (void)handle; (void)name; return NULL; }
void lmb_os_dl_close(void *handle) { (void)handle; }
int lmb_os_exe_dir(char *buf, size_t cap) { (void)buf; (void)cap; return -1; }
int lmb_os_user_plugin_dir(char *buf, size_t cap) { (void)buf; (void)cap; return -1; }
void lmb_os_each_library(const char *dir, void (*fn)(void *, const char *), void *user)
{
    (void)dir; (void)fn; (void)user;
}
int lmb_os_getenv(const char *name, char *buf, size_t cap)
{
    const char *v = getenv(name);
    if (!v || strlen(v) >= cap)
        return -1;
    strcpy(buf, v);
    return 0;
}

#elif defined(_WIN32)
#include <windows.h>

static wchar_t *widen(const char *s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0)
        return NULL;
    wchar_t *w = malloc((size_t)n * sizeof *w);
    if (w && MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}

static int narrow(const wchar_t *w, char *buf, size_t cap)
{
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, (int)cap, NULL, NULL);
    return n > 0 ? 0 : -1;
}

int lmb_os_can_load(void) { return 1; }

void *lmb_os_dl_open(const char *path)
{
    wchar_t *w = widen(path);
    if (!w)
        return NULL;
    /* The plugin's own folder is searched for its dependencies (libusb next to it). A file that is
     * no library (or a broken one) must fail, not open Windows' "Bad Image" message box: nobody may
     * be there to close it, and the call waits for it. */
    DWORD old_mode = 0;
    const BOOL quiet = SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &old_mode);
    HMODULE h = LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (quiet)
        SetThreadErrorMode(old_mode, NULL);
    free(w);
    return (void *)h;
}

void *lmb_os_dl_sym(void *handle, const char *name)
{
    FARPROC p = GetProcAddress((HMODULE)handle, name);
    void *out;
    memcpy(&out, &p, sizeof out);
    return out;
}

void lmb_os_dl_close(void *handle)
{
    if (handle)
        FreeLibrary((HMODULE)handle);
}

int lmb_os_exe_dir(char *buf, size_t cap)
{
    wchar_t w[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(NULL, w, (DWORD)(sizeof w / sizeof w[0]));
    if (n == 0 || n >= sizeof w / sizeof w[0])
        return -1;
    wchar_t *slash = wcsrchr(w, L'\\');
    if (!slash)
        return -1;
    *slash = L'\0';
    return narrow(w, buf, cap);
}

int lmb_os_getenv(const char *name, char *buf, size_t cap)
{
    wchar_t *wname = widen(name);
    if (!wname)
        return -1;
    wchar_t w[4096];
    const DWORD n = GetEnvironmentVariableW(wname, w, (DWORD)(sizeof w / sizeof w[0]));
    free(wname);
    if (n == 0 || n >= sizeof w / sizeof w[0])
        return -1;
    return narrow(w, buf, cap);
}

int lmb_os_user_plugin_dir(char *buf, size_t cap)
{
    char base[1024];
    if (lmb_os_getenv("LOCALAPPDATA", base, sizeof base) != 0)
        return -1;
    const int n = snprintf(buf, cap, "%s\\libmybench\\plugins", base);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

void lmb_os_each_library(const char *dir, void (*fn)(void *user, const char *path), void *user)
{
    const size_t len = strlen(dir) + 3;
    char *pattern = malloc(len);
    if (!pattern)
        return;
    snprintf(pattern, len, "%s\\*", dir);
    wchar_t *wpattern = widen(pattern);
    free(pattern);
    if (!wpattern)
        return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wpattern, &fd);
    free(wpattern);
    if (h == INVALID_HANDLE_VALUE)
        return;
    char **names = NULL;
    size_t n = 0, capn = 0;
    do {
        char name[MAX_PATH * 3];
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        if (narrow(fd.cFileName, name, sizeof name) == 0 && is_library_name(name))
            (void)push_name(&names, &n, &capn, name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    each_sorted(names, n, dir, '\\', fn, user);
}

#else /* POSIX */
#include <dirent.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

int lmb_os_can_load(void) { return 1; }

void *lmb_os_dl_open(const char *path)
{
    return dlopen(path, RTLD_NOW | RTLD_LOCAL);
}

void *lmb_os_dl_sym(void *handle, const char *name)
{
    return dlsym(handle, name);
}

void lmb_os_dl_close(void *handle)
{
    if (handle)
        dlclose(handle);
}

int lmb_os_exe_dir(char *buf, size_t cap)
{
    char path[4096];
#if defined(__APPLE__)
    uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0)
        return -1;
    char real[4096];
    if (realpath(path, real))
        snprintf(path, sizeof path, "%s", real);
#else
    const ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    if (n <= 0)
        return -1;
    path[n] = '\0';
#endif
    char *slash = strrchr(path, '/');
    if (!slash)
        return -1;
    *slash = '\0';
    if (strlen(path) >= cap)
        return -1;
    strcpy(buf, path);
    return 0;
}

int lmb_os_getenv(const char *name, char *buf, size_t cap)
{
    const char *v = getenv(name);
    if (!v || strlen(v) >= cap)
        return -1;
    strcpy(buf, v);
    return 0;
}

int lmb_os_user_plugin_dir(char *buf, size_t cap)
{
    char home[1024];
    if (lmb_os_getenv("HOME", home, sizeof home) != 0 || !home[0])
        return -1;
#if defined(__APPLE__)
    const int n = snprintf(buf, cap, "%s/Library/Application Support/libmybench/plugins", home);
#else
    const int n = snprintf(buf, cap, "%s/.local/lib/libmybench/plugins", home);
#endif
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

void lmb_os_each_library(const char *dir, void (*fn)(void *user, const char *path), void *user)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    char **names = NULL;
    size_t n = 0, capn = 0;
    const struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!is_library_name(e->d_name))
            continue;
        const size_t len = strlen(dir) + 1 + strlen(e->d_name) + 1;
        char *path = malloc(len);
        if (!path)
            break;
        snprintf(path, len, "%s/%s", dir, e->d_name);
        struct stat st;
        const int regular = stat(path, &st) == 0 && S_ISREG(st.st_mode);
        free(path);
        if (regular)
            (void)push_name(&names, &n, &capn, e->d_name);
    }
    closedir(d);
    each_sorted(names, n, dir, '/', fn, user);
}
#endif
