// SPDX-License-Identifier: GPL-3.0-or-later
/* The info carplay hands Cinemo's SetInitialInfoResponse, as far as this
 * fork's phone turn card reads it (CarPlay 22.28.3 with NmeCarPlay r15;
 * wocpatch.c "The phone's own turn card"): the displays at +0x38 (their
 * count at +0x40), 0x70 bytes each; in a display its uuid at +0x28 and its
 * view areas at +0x40 (their count at +0x48), 32 bytes each: width,
 * height, x, y, the safe area (NULL: none), a byte of flags. */
#ifndef WOC_TEST_PC_INFO_H
#define WOC_TEST_PC_INFO_H
#include <stddef.h>
#include <stdint.h>

struct pc_safe { uint32_t w, h, x, y, flag; };
struct pc_area { uint32_t w, h, x, y; struct pc_safe *safe; unsigned char flags, pad[7]; };
struct pc_display {
    unsigned char before[0x28];
    const char *uuid;                /* +0x28 */
    unsigned char between[0x10];
    struct pc_area *areas;           /* +0x40 */
    size_t nareas;                   /* +0x48 */
    unsigned char after[0x20];
};
struct pc_info {
    unsigned char before[0x38];
    struct pc_display *displays;     /* +0x38 */
    size_t ndisplays;                /* +0x40 */
};

_Static_assert(sizeof(struct pc_area) == 32, "a view area is 32 bytes");
_Static_assert(sizeof(struct pc_display) == 0x70, "a display is 0x70 bytes");
_Static_assert(offsetof(struct pc_display, uuid) == 0x28 && offsetof(struct pc_display, areas) == 0x40 &&
               offsetof(struct pc_display, nareas) == 0x48, "a display's fields");
_Static_assert(offsetof(struct pc_info, displays) == 0x38 && offsetof(struct pc_info, ndisplays) == 0x40, "the info's");
#endif
