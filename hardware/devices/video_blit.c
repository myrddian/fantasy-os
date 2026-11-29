#include "video_blit.h"

#include "video_internal.h"

#include <string.h>

static uint32_t operand_transfers(VideoBlitOperand operand, uint32_t width, uint32_t height)
{
    uint32_t transfers = height * ((width + 1) / 2);
    if ((width & 1) == 0) {
        /* Only even widths incur an extra transfer for an odd row start. */
        uint32_t first_odd = operand.offset & 1;
        uint32_t odd_rows = (operand.stride & 1) ? (height + first_odd) / 2 : height * first_odd;
        transfers += odd_rows;
    }
    return transfers;
}

uint32_t video_blit_cost(const VideoBlit *blit)
{
    if (blit->width == 0 || blit->height == 0) {
        return 0;
    }

    /* A logic mode reads each destination transfer before it writes it. */
    uint32_t transfers = operand_transfers(blit->destination, blit->width, blit->height);
    if (blit->mode != VIDEO_BLIT_LOGIC_REPLACE) {
        transfers *= 2;
    }
    if (blit->operation != VIDEO_BLIT_FILL) {
        transfers += operand_transfers(blit->source, blit->width, blit->height);
    }
    return 32 + 8 * blit->height + 2 * transfers;
}

static void copy_keyed_row(const uint8_t *source, uint8_t *destination, uint32_t width, uint8_t key,
                           bool reverse)
{
    for (uint32_t column = 0; column < width; column++) {
        uint32_t index = reverse ? width - 1 - column : column;
        uint8_t pixel = source[index];
        if (pixel != key) {
            destination[index] = pixel;
        }
    }
}

static void transfer(uint8_t *state, const VideoBlit *blit)
{
    const uint8_t *source =
        state + video_surface_region(blit->source.surface).offset + blit->source.offset;
    uint8_t *destination =
        state + video_surface_region(blit->destination.surface).offset + blit->destination.offset;
    bool reverse = video_blit_overlap(blit) && blit->destination.offset > blit->source.offset;

    for (uint32_t row = 0; row < blit->height; row++) {
        uint32_t index = reverse ? blit->height - 1 - row : row;
        const uint8_t *source_row = source + index * blit->source.stride;
        uint8_t *destination_row = destination + index * blit->destination.stride;
        if (blit->mode != VIDEO_BLIT_LOGIC_REPLACE) {
            video_blit_logic_row(blit, destination_row, source_row, reverse);
            continue;
        }
        switch (blit->operation) {
        case VIDEO_BLIT_COPY:
            memmove(destination_row, source_row, blit->width);
            break;
        case VIDEO_BLIT_FILL:
            memset(destination_row, blit->color, blit->width);
            break;
        case VIDEO_BLIT_COLOR_KEY:
            copy_keyed_row(source_row, destination_row, blit->width, blit->color, reverse);
            break;
        }
    }
}

static void admit(uint8_t *state, const VideoBlit *blit)
{
    uint32_t edges = video_blit_cost(blit);
    video_extension_write(state, VIDEO_BLIT_EDGES, edges);
    video_extension_write(state, VIDEO_BLIT_REMAINING, edges);
    if (edges == 0) {
        /* An empty operation retires on its START edge. Nothing reads PENDING between this bus
         * transaction and the edge's video tick, so raising it here is the same as in the tick. */
        irq_raise(state, IRQ_BLIT);
        return;
    }

    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC, blit->source.surface);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST, blit->destination.surface);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC_OFFSET, blit->source.offset);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_OFFSET, blit->destination.offset);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC_STRIDE, blit->source.stride);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_STRIDE, blit->destination.stride);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SIZE, (blit->height << 16) | blit->width);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_COMMAND,
                          ((uint32_t)blit->color << 8) | ((uint32_t)blit->mode << 4) |
                              (uint32_t)blit->operation);

    /* Operand locks and page selection hide the full reference-model result until retirement. */
    transfer(state, blit);
}

uint64_t video_blit_start(uint8_t *state, uint32_t value)
{
    if (value < VIDEO_BLIT_COPY || value > VIDEO_BLIT_COLOR_KEY) {
        return BUS_REFUSAL(VALUE);
    }

    VideoBlit blit = {
        .operation = (enum video_blit_operation)value,
        .color = (uint8_t)video_extension_read(state, VIDEO_BLIT_COLOR),
        .mode = (uint8_t)(video_read(state, VIDEO_BLIT_MODE) & 3),
    };
    enum video_blit_result result;
    if (video_blit_busy(state)) {
        result = VIDEO_BLIT_ENGINE_BUSY;
    } else if (video_read(state, VIDEO_STATE) == VIDEO_BUSY) {
        result = VIDEO_BLIT_RENDER_BUSY;
    } else {
        result = video_blit_resolve(state, &blit);
    }
    video_extension_write(state, VIDEO_BLIT_RESULT, result);
    if (result == VIDEO_BLIT_ACCEPTED) {
        admit(state, &blit);
    }
    return CONS32_BUS_READY;
}

void video_blit_tick(uint8_t *state)
{
    uint32_t remaining = video_extension_read(state, VIDEO_BLIT_REMAINING);
    if (remaining == 0) {
        return;
    }
    video_extension_write(state, VIDEO_BLIT_REMAINING, remaining - 1);
    if (remaining == 1) {
        irq_raise(state, IRQ_BLIT);
        for (uint32_t word = VIDEO_BLIT_ACTIVE_SRC; word <= VIDEO_BLIT_ACTIVE_COMMAND; word++) {
            video_extension_write(state, (enum video_extension_word)word, 0);
        }
    }
}
