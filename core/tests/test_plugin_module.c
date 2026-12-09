/* SPDX-License-Identifier: MPL-2.0
 * SPDX-FileCopyrightText: 2026 Martin Dolez
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy
 * of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */
/* A plugin for the tests: family "tplug" with one device, tplug:1 (DigitalIO), a simulated one,
 * sim:tplug (SimControl with named parameters), and one unusable device reported by the problems hook. It uses nothing from libmybench at run time. */

#include "libmybench/facets.h"
#include "libmybench/plugin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct tdev {
    lmb_digital_io dio;
    lmb_sim_control sc;
    uint32_t value;
    double gain;
    double mode;
    double resets;
    char note[32];
} tdev;

/* ---- named simulator parameters: gain (NUMBER 0..10 V), mode (CHOICE), note (TEXT), resets
 * (read-only NUMBER), reset (ACTION) ---- */
static const lmb_sim_parameter k_params[] = {
    {"gain", "Gain", "Signal", "V", LMB_SIM_NUMBER, 0, 0.0, 10.0, "", {0}},
    {"mode", "Mode", "Signal", "", LMB_SIM_CHOICE, 0, 0.0, 1.0, "sine|square", {0}},
    {"note", "Note", "Other", "", LMB_SIM_TEXT, 0, 0.0, 0.0, "", {0}},
    {"resets", "Resets", "Other", "", LMB_SIM_NUMBER, LMB_SIM_READ_ONLY, 0.0, -1.0, "", {0}},
    {"reset", "Reset", "Other", "", LMB_SIM_ACTION, 0, 0.0, 0.0, "", {0}},
};

static int sc_parameters(void *self, lmb_sim_parameter *out, size_t cap, size_t *count)
{
    (void)self;
    const size_t n = sizeof k_params / sizeof k_params[0];
    for (size_t i = 0; i < n && i < cap; i++)
        out[i] = k_params[i];
    *count = n;
    return LMB_OK;
}

static double *number_of(tdev *d, const char *name)
{
    return !strcmp(name, "gain") ? &d->gain : !strcmp(name, "mode") ? &d->mode : !strcmp(name, "resets") ? &d->resets : NULL;
}

static int sc_get_number(void *self, const char *name, double *value)
{
    double *v = number_of(self, name);
    if (!v)
        return LMB_ERR_NOT_FOUND;
    *value = *v;
    return LMB_OK;
}

static int sc_set_number(void *self, const char *name, double value)
{
    tdev *d = self;
    if (!strcmp(name, "reset")) {
        d->gain = 0;
        d->resets += 1;
        return LMB_OK;
    }
    if (!strcmp(name, "resets"))
        return LMB_ERR_UNSUPPORTED;
    double *v = number_of(d, name);
    if (!v)
        return LMB_ERR_NOT_FOUND;
    const double max = !strcmp(name, "gain") ? 10.0 : 1.0;
    if (!(value >= 0.0 && value <= max))
        return LMB_ERR_INVALID_ARG;
    *v = value;
    return LMB_OK;
}

static int sc_get_text(void *self, const char *name, char *out, size_t cap)
{
    tdev *d = self;
    if (strcmp(name, "note") != 0)
        return LMB_ERR_NOT_FOUND;
    if (cap == 0 || strlen(d->note) >= cap)
        return LMB_ERR_INVALID_ARG;
    memcpy(out, d->note, strlen(d->note) + 1);
    return LMB_OK;
}

static int sc_set_text(void *self, const char *name, const char *value)
{
    tdev *d = self;
    if (strcmp(name, "note") != 0)
        return LMB_ERR_NOT_FOUND;
    if (strlen(value) >= sizeof d->note)
        return LMB_ERR_INVALID_ARG;
    memcpy(d->note, value, strlen(value) + 1);
    return LMB_OK;
}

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

static void fill_info(lmb_device_info *i, int sim)
{
    memset(i, 0, sizeof *i);
    snprintf(i->id, sizeof i->id, sim ? "sim:tplug" : "tplug:1");
    snprintf(i->family, sizeof i->family, "tplug");
    snprintf(i->name, sizeof i->name, sim ? "Simulated plugin device" : "Plugin device");
    snprintf(i->transport, sizeof i->transport, sim ? "sim" : "usb");
    i->simulated = sim;
    i->facets = LMB_FACET_BIT(LMB_FACET_DIGITAL_IO) | (sim ? LMB_FACET_BIT(LMB_FACET_SIM_CONTROL) : 0u);
}

static int fam_enumerate(void *user, uint32_t flags, lmb_device_info *out, size_t cap, size_t *count)
{
    (void)user;
    size_t n = 0;
    if (!(flags & LMB_ENUM_ONLY_SIMULATED)) {
        if (n < cap)
            fill_info(&out[n], 0);
        n++;
    }
    if (!(flags & LMB_ENUM_NO_SIMULATED)) {
        if (n < cap)
            fill_info(&out[n], 1);
        n++;
    }
    *count = n;
    return LMB_OK;
}

static void dev_close(void *drv)
{
    free(drv);
}

static int dev_facet(void *drv, lmb_facet_kind kind, const void **out)
{
    tdev *d = drv;
    if (kind == LMB_FACET_DIGITAL_IO)
        *out = &d->dio;
    else if (kind == LMB_FACET_SIM_CONTROL && d->sc.self)
        *out = &d->sc;
    else
        return LMB_ERR_NO_FACET;
    return LMB_OK;
}

static int fam_open(void *user, const char *id, lmb_device_ops *ops, lmb_device_info *info)
{
    tfam *f = user;
    const int sim = !strcmp(id, "sim:tplug");
    if (!sim && strcmp(id, "tplug:1") != 0)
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
    if (sim) {
        d->sc.abi_version = LMB_ABI_VERSION;
        d->sc.size = sizeof d->sc;
        d->sc.self = d;
        d->sc.parameters = sc_parameters;
        d->sc.get_number = sc_get_number;
        d->sc.set_number = sc_set_number;
        d->sc.get_text = sc_get_text;
        d->sc.set_text = sc_set_text;
    }
    ops->drv = d;
    ops->close = dev_close;
    ops->facet = dev_facet;
    fill_info(info, sim);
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
