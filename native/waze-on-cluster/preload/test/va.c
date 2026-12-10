// SPDX-License-Identifier: GPL-3.0-or-later
/* The program preload_test.sh's view areas test preloads libwocpatch.so
 * into: it makes the CarPlay object as carplay does (CinemoCreateCarPlay,
 * fakesdk.c), hands it an info with two displays, prints the cluster
 * display's areas afterwards (they must be its own again), then writes the
 * index in argv[1] to the file argv[2] and waits for the switch. With "-"
 * for the index it writes nothing and only waits. With a third argument it
 * first calls ShowUI on the cluster as carplay's requestStream does.
 *   va <index>[ <url>]|- <file> [show]   */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct safe { uint32_t w, h, x, y, flag; };
struct area { uint32_t w, h, x, y; struct safe *safe; unsigned char flags; unsigned char pad[7]; };
int CinemoCreateCarPlay(void **pp);

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    void *obj = NULL;
    if (CinemoCreateCarPlay(&obj) != 0 || !obj) return 3;
    static struct safe cs = { 8, 368, 534, 72, 1 };
    static struct area main_area = { 1920, 720, 0, 0, NULL, 0, { 0 } };
    static struct area cl_area = { 1088, 480, 0, 0, &cs, 1, { 0 } };
    static unsigned char disp[2 * 0x70], info[0x300];
    *(const char **)(disp + 0x28) = "13997179-6b5c-4b0c-b182-4de0b4b3ff43";
    *(struct area **)(disp + 0x40) = &main_area;
    *(size_t *)(disp + 0x48) = 1;
    *(const char **)(disp + 0x70 + 0x28) = "dd44b566-fa53-4893-b573-b6344b262958";
    *(struct area **)(disp + 0x70 + 0x40) = &cl_area;
    *(size_t *)(disp + 0x70 + 0x48) = 1;
    *(unsigned char **)(info + 0x38) = disp;
    *(size_t *)(info + 0x40) = 2;
    void **vt = *(void ***)obj;
    int r = ((int (*)(void *, void *))vt[0xb0 / 8])(obj, info);
    printf("set %d, after: %zu %s\n", r, *(size_t *)(disp + 0x70 + 0x48),
           *(struct area **)(disp + 0x70 + 0x40) == &cl_area ? "own" : "NOT own");
    fflush(stdout);
    if (argc > 3) ((int (*)(void *, const char *, const char *))vt[0x58 / 8])(obj, "maps:/car/instrumentcluster/map", "dd44b566-fa53-4893-b573-b6344b262958");
    if (strcmp(argv[1], "-") != 0) {
        FILE *f = fopen(argv[2], "w");
        if (!f) return 4;
        fprintf(f, "%s\n", argv[1]);
        fclose(f);
    }
    sleep(2);
    return 0;
}
