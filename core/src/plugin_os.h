/* SPDX-License-Identifier: MPL-2.0
 * SPDX-FileCopyrightText: 2026 Martin Dolez
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy
 * of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */
/* Operating-system side of the plugin loader (plugin_os.c). Internal to the core. Paths are UTF-8. */
#ifndef LIBMYBENCH_PLUGIN_OS_H
#define LIBMYBENCH_PLUGIN_OS_H

#include <stddef.h>

#if defined(_WIN32)
#define LMB_PATH_LIST_SEP ';'
#else
#define LMB_PATH_LIST_SEP ':'
#endif

/** 1 where shared libraries can be loaded at run time. */
int lmb_os_can_load(void);
/** Load a shared library (local symbols); NULL on failure. */
void *lmb_os_dl_open(const char *path);
void *lmb_os_dl_sym(void *handle, const char *name);
void lmb_os_dl_close(void *handle);
/** Folder of the running executable, without a trailing separator; 0 on success. */
int lmb_os_exe_dir(char *buf, size_t cap);
/** The user's plugin folder (see device.h); 0 on success. */
int lmb_os_user_plugin_dir(char *buf, size_t cap);
/** Call fn for every regular file in dir whose name ends in a shared-library suffix, in name order. */
void lmb_os_each_library(const char *dir, void (*fn)(void *user, const char *path), void *user);
/** Environment variable as UTF-8 into buf; 0 when set and it fits. */
int lmb_os_getenv(const char *name, char *buf, size_t cap);

#endif
