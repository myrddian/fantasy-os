#include "video_blit.h"

#include "video_internal.h"

#include <stddef.h>

/* The line operation of the Blitter, peripherals v11. A Bresenham stepper walks every pixel of the
 * unclipped line from the start point. The error term starts at minus the major length, gains twice
 * the minor length per step, and a minor step is taken when it passes zero, or reaches zero while
 * the minor direction is positive, so exact halves go toward +x or +y. Pixels outside the page are
 * skipped without changing the steps. */

typedef struct {
    int32_t x, y;
    int32_t sx, sy;
    int32_t major, minor;
    bool x_major;
} LineSteps;

static int32_t magnitude(int32_t value)
{
    return value < 0 ? -value : value;
}

static LineSteps line_steps(const VideoBlit *blit)
{
    LineSteps steps = {
        .x = video_signed_halfword(blit->line_start),
        .y = video_signed_halfword(blit->line_start >> 16),
    };
    int32_t dx = video_signed_halfword(blit->line_end) - steps.x;
    int32_t dy = video_signed_halfword(blit->line_end >> 16) - steps.y;
    steps.sx = dx < 0 ? -1 : 1;
    steps.sy = dy < 0 ? -1 : 1;
    steps.x_major = magnitude(dx) >= magnitude(dy);
    steps.major = steps.x_major ? magnitude(dx) : magnitude(dy);
    steps.minor = steps.x_major ? magnitude(dy) : magnitude(dx);
    return steps;
}

uint32_t video_blit_line_walk(const VideoBlit *blit, uint8_t *page)
{
    LineSteps s = line_steps(blit);
    int32_t width = (int32_t)blit->destination.stride;
    int32_t height = (int32_t)(video_surface_region(blit->destination.surface).bytes / (uint32_t)width);
    bool minor_positive = (s.x_major ? s.sy : s.sx) > 0;
    int32_t error = -s.major;
    uint32_t drawn = 0;

    for (int32_t step = 0; step <= s.major; step++) {
        if (s.x >= 0 && s.x < width && s.y >= 0 && s.y < height) {
            drawn++;
            if (page != NULL) {
                uint8_t *pixel = page + (uint32_t)s.y * (uint32_t)width + (uint32_t)s.x;
                *pixel = video_blit_logic(blit->mode, *pixel, blit->color);
            }
        }

        error += 2 * s.minor;
        bool minor_step = error > 0 || (error == 0 && minor_positive);
        if (minor_step) {
            error -= 2 * s.major;
        }
        s.x += s.x_major || minor_step ? s.sx : 0;
        s.y += !s.x_major || minor_step ? s.sy : 0;
    }
    return drawn;
}
