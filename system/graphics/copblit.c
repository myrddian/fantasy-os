#include "copblit.h"

#include <cons32.h>
#include <kernel.h>

#define CTRL_C 3

static void wait_vblank(void)
{
    uint32_t frame = *CONS32_VIDEO_FRAME;

    while (*CONS32_VIDEO_FRAME == frame) {
    }
}

static bool quit_requested(void)
{
    while (KeyAvail()) {
        int32_t key = GetChar();
        if (key == CTRL_C || key == 'q' || key == 'Q') {
            return true;
        }
    }
    return false;
}

static void wait_for_idle(void)
{
    while ((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) || (*CONS32_VIDEO_STATUS & 3u) != 0) {
    }
}

static void flip(void)
{
    uint32_t count = *CONS32_RASTER_FLIPS_640;
    *CONS32_RASTER_FLIP = CONS32_BUFFER_640;
    while (*CONS32_RASTER_FLIPS_640 == count) {
    }
}

static bool paint_sparks(void)
{
    static const uint16_t sparks[10][2] = {
        {23, 27},  {50, 95},  {83, 11},   {161, 119}, {212, 47},
        {324, 24}, {433, 35}, {500, 120}, {595, 54},  {622, 109},
    };
    for (uint32_t i = 0; i < 10; i++) {
        int32_t x = sparks[i][0];
        int32_t y = sparks[i][1];
        if (!demo_fill(x - 2, y, 5, 1, SPARK_INDEX) || !demo_fill(x, y - 2, 1, 5, SPARK_INDEX)) {
            return false;
        }
    }
    return true;
}

static bool paint_stage(void)
{
    if (!demo_fill(0, 0, RASTER_WIDTH, RASTER_HEIGHT, SKY_INDEX) || !paint_sparks() ||
        !demo_fill(0, SPLIT_Y, RASTER_WIDTH, 2, LINE_INDEX) ||
        !demo_fill(0, SPLIT_Y + 5, RASTER_WIDTH, 1, LINE_INDEX)) {
        return false;
    }
    for (uint32_t i = 0; i < 6; i++) {
        uint32_t length = 60 - 5 * i;
        int32_t y = 183 + (int32_t)(12 * i + i * i);
        if (!demo_fill(0, y, length, 1, LINE_INDEX) ||
            !demo_fill(RASTER_WIDTH - (int32_t)length, y, length, 1, LINE_INDEX)) {
            return false;
        }
    }
    return demo_fill(0, 452, RASTER_WIDTH, 1, LINE_INDEX) &&
           demo_fill(0, 460, RASTER_WIDTH, 2, LINE_INDEX) &&
           demo_fill(0, 472, RASTER_WIDTH, 1, LINE_INDEX);
}

static bool prepare_display(void)
{
    /* A former owner's release can still be waiting for a blank. */
    *CONS32_GRAPHICS_RELEASE = 1;
    wait_for_idle();
    wait_vblank();

    *CONS32_VIDEO_RASTER = 0;
    *CONS32_MODE = 1;
    demo_setup_logo();
    demo_setup_display();
    *CONS32_PRESENT_KEY = SKY_INDEX;
    *CONS32_PRESENT_CONTROL = 0;
    *CONS32_PRESENT_ORIGIN = CONS32_PACK_XY(LOGO_X, LOGO_Y);
    *CONS32_PRESENT_CLIP_ORIGIN = 0;
    *CONS32_PRESENT_CLIP_SIZE = CONS32_PACK_XY(RASTER_WIDTH, RASTER_HEIGHT);
    *CONS32_RASTER_BUFFER_CONTROL = CONS32_BUFFER_640;
    while ((*CONS32_RASTER_BUFFER_STATUS & CONS32_BUFFER_640) == 0) {
    }

    *CONS32_BLIT_DST = (uint32_t)CONS32_FRAMEBUFFER;
    *CONS32_BLIT_DST_STRIDE = 0;
    for (uint32_t page = 0; page < 2; page++) {
        if (!paint_stage()) {
            return false;
        }
        flip();
    }
    return true;
}

static bool draw_frame(uint32_t frame)
{
    if (!demo_fill(OBJECT_X, OBJECT_Y, OBJECT_WIDTH, OBJECT_HEIGHT, SKY_INDEX) ||
        !demo_draw_object(frame)) {
        return false;
    }
    wait_for_idle();
    demo_wobble(frame);
    *CONS32_VIDEO_SUBMIT = 1;
    flip();
    return true;
}

int main(void)
{
    if (GraphicsAcquire() != 0) {
        Print("COPBLIT: graphics device busy\n");
        return 1;
    }
    Print("COPBLIT. Q or Ctrl-C returns to the shell.\n");
    if (!prepare_display() || !draw_frame(0)) {
        Print("COPBLIT: transfer refused\n");
        return 1;
    }
    *CONS32_MODE = 0;
    for (uint32_t frame = 1; !quit_requested(); frame++) {
        if (!draw_frame(frame)) {
            Print("COPBLIT: transfer refused\n");
            return 1;
        }
    }
    return 0;
}
