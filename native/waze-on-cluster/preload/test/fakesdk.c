// SPDX-License-Identifier: GPL-3.0-or-later
/* A stand-in for Cinemo's SDK, for preload_test.sh's view areas test:
 * CinemoCreateCarPlay makes an object whose table of methods has
 * SetInitialInfoResponse at 0xb0 (it prints the view areas of every display
 * it gets), UpdateViewArea at 0xf8 (uuid, ms, index, then the list of
 * adjacent areas and its count, which NmeCarPlay reads; any shows in the
 * print), ShowUI at 0x58 and ForceKeyframe at 0x38 (each prints the call),
 * as NmeCarPlay r15 lays them out. A list that is no pointer, or a count no
 * area table has, prints "update ... not a list" instead: on the car,
 * carplay crashed reading such a list (0x93158). */
#include <stdint.h>
#include <stdio.h>

struct safe { uint32_t w, h, x, y, flag; };
struct area { uint32_t w, h, x, y; struct safe *safe; unsigned char flags; unsigned char pad[7]; };

static int set_info(void *self, void *info) {
    (void)self;
    unsigned char *in = info, *disp = *(unsigned char **)(in + 0x38);
    size_t nd = *(size_t *)(in + 0x40);
    for (size_t i = 0; i < nd; i++) {
        unsigned char *d = disp + i * 0x70;
        struct area *a = *(struct area **)(d + 0x40);
        size_t n = *(size_t *)(d + 0x48);
        printf("info %s %zu", *(const char **)(d + 0x28), n);
        for (size_t k = 0; k < n; k++) {
            printf(" %ux%u+%u+%u", a[k].w, a[k].h, a[k].x, a[k].y);
            if (a[k].safe) printf("/%ux%u+%u+%u:%u", a[k].safe->w, a[k].safe->h, a[k].safe->x, a[k].safe->y, a[k].safe->flag);
            printf(":%u", a[k].flags);
        }
        printf("\n");
    }
    fflush(stdout);
    return 0;
}

static int sessions;
static int update(void *self, const char *uuid, uint32_t ms, uint32_t idx, const uint32_t *adjacent, uint32_t n) {
    (void)self;
    if (!sessions++) return 13;     /* no session yet, once */
    if ((uintptr_t)adjacent < 4096 || n > 8) {
        printf("update %s %u %u not a list: %p, %u of them\n", uuid, ms, idx, (const void *)adjacent, n);
        fflush(stdout);
        return 0;
    }
    printf("update %s %u %u adjacent", uuid, ms, idx);
    for (uint32_t k = 0; k < n; k++) printf(" %u", adjacent[k]);
    printf("\n");
    fflush(stdout);
    return 0;
}

static int show_ui(void *self, const char *url, const char *uuid) {
    (void)self;
    printf("showui %s %s\n", url, uuid);
    fflush(stdout);
    return 0;
}

static int keyframe(void *self, const char *uuid) {
    (void)self;
    printf("keyframe %s\n", uuid);
    fflush(stdout);
    return 0;
}

static void *table[2 + 40] = { 0, 0 };
static struct { void **vt; } object;

int CinemoCreateCarPlay(void **pp) {
    table[2 + 0xb0 / 8] = (void *)set_info;
    table[2 + 0xf8 / 8] = (void *)update;
    table[2 + 0x58 / 8] = (void *)show_ui;
    table[2 + 0x38 / 8] = (void *)keyframe;
    object.vt = table + 2;
    *pp = &object;
    return 0;
}
