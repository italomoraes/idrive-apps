// SPDX-License-Identifier: GPL-3.0-or-later
/* The program preload_test.sh drives libwocpatch.so's phone turn card hook
 * with (this fork's; wocpatch.c "The phone's own turn card"): it plays
 * carplay against the Cinemo stand-in (cinemo.c). It makes the CarPlay
 * object (CinemoCreateCarPlay), prints
 *   carplay <hooked|stock>
 * (hooked: its vtable is a copy on the heap, in no loaded object), then
 * plays a session: hands the object an info with two displays, the main
 * one (MAIN, 1920x720, no safe area) and the cluster (CLUSTER, 1088x480
 * with the safe area 8x368+534+72, flag 1, and a second view area), as
 * carplay does when a phone session starts (SetInitialInfoResponse), then
 * asks for the cluster's stream with the plan's map-alone URL (ShowUI), as
 * its requestStream does. The stand-in prints what it got; then
 *   kept <yes|no>
 * says whether the info holds carplay's own view areas and safe area again.
 * With `twice <file>` it removes <file> and plays a second session. With
 * `main` the session's ShowUI goes to the main display. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "pc_info.h"

int CinemoCreateCarPlay(void **out);

#define MAIN "9a1c5c6e-0000-4000-8000-000000000001"
#define CLUSTER "dd44b566-fa53-4893-b573-b6344b262958"
#define MAP_URL "maps:/car/instrumentcluster/map"

typedef long (*set_info_fn)(void *, struct pc_info *);
typedef long (*show_ui_fn)(void *, const char *, const char *);

static int in_object(const void *a) {
    Dl_info info;
    return dladdr(a, &info) && info.dli_fbase;
}

static void session(void *obj, const char *show_on) {
    void **vt = *(void ***)obj;
    static struct pc_safe cluster_safe = { 8, 368, 534, 72, 1 };
    static struct pc_area main_areas[1] = { { 1920, 720, 0, 0, NULL, 0, { 0 } } };
    static struct pc_area cluster_areas[2] = { { 1088, 480, 0, 0, &cluster_safe, 3, { 0 } },
                                               { 1088, 480, 0, 0, NULL, 0, { 0 } } };
    static struct pc_display displays[2];
    static struct pc_info info;
    memset(displays, 0, sizeof displays);
    memset(&info, 0, sizeof info);
    displays[0].uuid = MAIN;
    displays[0].areas = main_areas;
    displays[0].nareas = 1;
    displays[1].uuid = CLUSTER;
    displays[1].areas = cluster_areas;
    displays[1].nareas = 2;
    info.displays = displays;
    info.ndisplays = 2;
    long r = ((set_info_fn)vt[22])(obj, &info);
    printf("set info %ld\n", r);
    r = ((show_ui_fn)vt[11])(obj, MAP_URL, show_on);
    printf("show ui %ld\n", r);
    int kept = displays[0].areas == main_areas && displays[1].areas == cluster_areas && cluster_areas[0].safe == &cluster_safe &&
               cluster_safe.w == 8 && cluster_safe.h == 368 && cluster_safe.x == 534 && cluster_safe.y == 72 && cluster_safe.flag == 1;
    printf("kept %s\n", kept ? "yes" : "no");
    fflush(stdout);
}

int main(int argc, char **argv) {
    void *obj = NULL;
    if (CinemoCreateCarPlay(&obj) != 0 || !obj) { puts("no object"); return 1; }
    printf("carplay %s\n", in_object(*(void **)obj) ? "stock" : "hooked");
    fflush(stdout);
    const char *show_on = argc > 1 && strcmp(argv[1], "main") == 0 ? MAIN : CLUSTER;
    session(obj, show_on);
    if (argc > 2 && strcmp(argv[1], "twice") == 0) {
        unlink(argv[2]);
        session(obj, CLUSTER);
    }
    return 0;
}
