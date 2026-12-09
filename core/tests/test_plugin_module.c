/* SPDX-License-Identifier: MPL-2.0
 * SPDX-FileCopyrightText: 2026 Martin Dolez
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy
 * of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */
/* A plugin for the tests: family "tplug" with one device, tplug:1 (DigitalIO), and one unusable
 * device reported by the problems hook. It uses nothing from libmybench at run time. */

#include "libmybench/facets.h"
#include "libmybench/plugin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct tdev {
    lmb_digital_io dio;
    uint32_t value;
} tdev;

typedef struct tfam {
    int opened;
} tfam;

static int dio_info(void *self, lmb_digital_io_info *out)
{
    (void)self;
    out->lines = 4;
    return LMB_OK;
}

static int dio_write(void *self, uint32_t value, uint32_t mask)
{
    tdev *d = self;
    d->value = (d->value & ~mask) | (value & mask);
    return LMB_OK;
}

static int dio_read(void *self, uint32_t *levels)
{
    *levels = ((tdev *)self)->value;
    return LMB_OK;
}

static void fill_info(lmb_device_info *i)
{
    memset(i, 0, sizeof *i);
    snprintf(i->id, sizeof i->id, "tplug:1");
    snprintf(i->family, sizeof i->family, "tplug");
    snprintf(i->name, sizeof i->name, "Plugin device");
    snprintf(i->transport, sizeof i->transport, "usb");
    i->facets = LMB_FACET_BIT(LMB_FACET_DIGITAL_IO);
}

static int fam_enumerate(void *user, uint32_t flags, lmb_device_info *out, size_t cap, size_t *count)
{
    (void)user;
    if (flags & LMB_ENUM_ONLY_SIMULATED) {
        *count = 0;
        return LMB_OK;
    }
    if (cap)
        fill_info(&out[0]);
    *count = 1;
    return LMB_OK;
}

static void dev_close(void *drv)
{
    free(drv);
}

static int dev_facet(void *drv, lmb_facet_kind kind, const void **out)
{
    tdev *d = drv;
    if (kind != LMB_FACET_DIGITAL_IO)
        return LMB_ERR_NO_FACET;
    *out = &d->dio;
    return LMB_OK;
}

static int fam_open(void *user, const char *id, lmb_device_ops *ops, lmb_device_info *info)
{
    tfam *f = user;
    if (strcmp(id, "tplug:1") != 0)
        return LMB_ERR_NOT_FOUND;
    tdev *d = calloc(1, sizeof *d);
    if (!d)
        return LMB_ERR_NO_MEM;
    d->dio.abi_version = LMB_ABI_VERSION;
    d->dio.size = sizeof d->dio;
    d->dio.self = d;
    d->dio.get_info = dio_info;
    d->dio.write = dio_write;
    d->dio.read = dio_read;
    ops->drv = d;
    ops->close = dev_close;
    ops->facet = dev_facet;
    fill_info(info);
    f->opened++;
    return LMB_OK;
}

static int fam_problems(void *user, lmb_device_problem *out, size_t cap, size_t *count)
{
    (void)user;
    if (cap) {
        memset(&out[0], 0, sizeof out[0]);
        snprintf(out[0].where, sizeof out[0].where, "USB\\VID_1234&PID_0001\\XYZ");
        snprintf(out[0].serial, sizeof out[0].serial, "XYZ");
        snprintf(out[0].detail, sizeof out[0].detail, "No driver");
        out[0].kind = LMB_PROBLEM_NO_DRIVER;
        out[0].os_code = 0x1c;
    }
    *count = 1;
    return LMB_OK;
}

static void fam_destroy(void *user)
{
    free(user);
}

static int new_family(size_t index, lmb_family *out)
{
    if (index > 0)
        return LMB_ERR_NOT_FOUND;
    tfam *f = calloc(1, sizeof *f);
    if (!f)
        return LMB_ERR_NO_MEM;
    memset(out, 0, sizeof *out);
    out->abi_version = LMB_ABI_VERSION;
    out->size = sizeof *out;
    out->name = "tplug";
    out->user = f;
    out->enumerate = fam_enumerate;
    out->open = fam_open;
    out->destroy = fam_destroy;
    out->problems = fam_problems;
    return LMB_OK;
}

static const lmb_plugin plugin = {LMB_ABI_VERSION, sizeof(lmb_plugin), "test-plugin", "1.2.3", "MPL-2.0",
                                  new_family};

LMB_PLUGIN_EXPORT const lmb_plugin *lmb_plugin_entry(void);
LMB_PLUGIN_EXPORT const lmb_plugin *lmb_plugin_entry(void)
{
    return &plugin;
}
