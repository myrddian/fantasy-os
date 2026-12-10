/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdint.h>

/* Bare metal, no kernel and no LIBGFX: commits one FILL on a Graphics V2 machine and then shows
 * the published frame. A V1 machine faults on the first write to GFX_CONTROL (F005C304). */

#define MODE ((volatile uint32_t *)0xF0056000)
#define VIDEO_FRAME ((volatile uint32_t *)0xF005C008)
#define VIDEO_RASTER ((volatile uint32_t *)0xF005C010)
#define GFX_CONTROL ((volatile uint32_t *)0xF005C304)
#define GFX_STATUS ((volatile uint32_t *)0xF005C308)
#define GFX_COMMIT ((volatile uint32_t *)0xF005C30C)
#define GFX_COMMIT_RESULT ((volatile uint32_t *)0xF005C314)
#define PALETTE ((volatile uint32_t *)0xF0050000)
#define SLOT(n) ((volatile uint32_t *)(0xF0260000u + 64u * (n)))
#define LIST ((volatile uint32_t *)0xF0264000)

#define COMMIT_STATE_PENDING 2u
#define SURFACE_VRAM_RASTER_ROLE 0x80001003u
#define FILL_OPCODE 0x35u
#define FILL_SLOT 32u
#define SURFACE_SLOT 1u

static void set_palette(void)
{
    PALETTE[0] = 0x101820u;
    PALETTE[1] = 0x3282B8u;
    PALETTE[2] = 0xE16055u;
}

static void set_frame_descriptor(void)
{
    volatile uint32_t *frame = SLOT(0);

    frame[0] = 0x00000000u;
    frame[1] = 0x000C0000u;
    frame[2] = 0x00180000u;
    frame[3] = 0x001CB000u;
    frame[4] = 0x01E00280u;
    frame[5] = 0x11u;
}

/* An 8 bpp VRAM surface at base 0, 1024 x 768, stride 1024, display role 1. */
static void set_surface(void)
{
    volatile uint32_t *surface = SLOT(SURFACE_SLOT);

    surface[0] = 0;
    surface[1] = (768u << 16) | 1024u;
    surface[2] = 1024u;
    surface[3] = SURFACE_VRAM_RASTER_ROLE;
}

/* FILL of 8 x 4 pixels at (4, 5) of the surface with palette index 1. */
static void set_fill(void)
{
    volatile uint32_t *transfer = SLOT(FILL_SLOT);

    transfer[0] = 0;
    transfer[1] = SURFACE_SLOT;
    transfer[2] = 0;
    transfer[3] = (5u << 16) | 4u;
    transfer[6] = (4u << 16) | 8u;
    transfer[7] = 1u;
    transfer[8] = 0;
    LIST[0] = (FILL_OPCODE << 24) | FILL_SLOT;
    LIST[1] = 0;
}

int main(void)
{
    *MODE = 0;
    *VIDEO_RASTER = 1;
    set_palette();
    set_frame_descriptor();
    set_surface();
    set_fill();

    *GFX_CONTROL = 3;
    *GFX_COMMIT = 1;
    while (((*GFX_STATUS >> 4) & 3u) != COMMIT_STATE_PENDING) {
        if (((*GFX_STATUS >> 4) & 3u) == 3u) {
            return 2;
        }
    }
    if (*GFX_COMMIT_RESULT != 0) {
        return 1;
    }
    *GFX_CONTROL = 2;
    for (;;) {
        (void)*VIDEO_FRAME;
    }
}
