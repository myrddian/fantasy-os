/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

static uint32_t smaller(uint32_t current, uint32_t distance)
{
    return distance != 0 && (current == 0 || distance < current) ? distance : current;
}

/* The scheduled events the quiet-edge skip must not cross: the next upload drain, the end of a
 * copy window and the completion edge of a RUNNING frame. */
uint32_t gfx2_next_event(const uint8_t *state)
{
    /* VALIDATING with distance 0 is a COMMIT whose edge has not ticked: the next tick opens the
     * window, so it is an event too. A live run never meets it in a quiet span. */
    uint32_t window = gfx2_word(state, GFX2_COPY_WINDOW);
    if (gfx2_word(state, GFX2_COMMIT_STATE) == GFX2_COMMIT_VALIDATING && window == 0) {
        window = 1;
    }
    uint32_t event = smaller(0, gfx2_word(state, GFX2_UPLOAD_NEXT_DRAIN));
    event = smaller(event, window);
    if (gfx2_word(state, GFX2_FRAME_STATE) == GFX2_FRAME_RUNNING) {
        event = smaller(event, gfx2_word(state, GFX2_FRAME_REMAINING));
    }
    return event;
}

static void advance_distance(uint8_t *state, uint32_t word, uint32_t edges)
{
    uint32_t distance = gfx2_word(state, word);
    if (distance != 0) {
        gfx2_word_write(state, word, distance - edges);
    }
}

/* Applies quiet edges, which are fewer than the distance to any event. */
void gfx2_advance_quiet(uint8_t *state, uint32_t edges)
{
    advance_distance(state, GFX2_COPY_WINDOW, edges);
    advance_distance(state, GFX2_UPLOAD_NEXT_DRAIN, edges);
    if (gfx2_word(state, GFX2_FRAME_STATE) == GFX2_FRAME_RUNNING) {
        advance_distance(state, GFX2_FRAME_REMAINING, edges);
    }
}
