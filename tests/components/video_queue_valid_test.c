#include "video_test.h"

#include "../../hardware/devices/video_blit.h"
#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>

/* State validation of the Blitter queue words, peripherals v11 § Reset and device state. */

#define DESCRIPTOR (CONS32_BLIT_SCRATCH_BASE + UINT32_C(0x100))

typedef struct {
    enum video_word word;
    uint32_t value;
} BadQueueWord;

static void reject_queue_words(uint8_t *state, const BadQueueWord *changes, size_t count)
{
    assert(cons32_devices_valid(state) == 1);
    for (size_t i = 0; i < count; i++) {
        uint32_t previous = video_read(state, changes[i].word);
        video_write(state, changes[i].word, changes[i].value);
        assert(cons32_devices_valid(state) == 0);
        video_write(state, changes[i].word, previous);
    }
    assert(cons32_devices_valid(state) == 1);
}

static void queue_valid_checks_idle_words(uint8_t *state)
{
    static const BadQueueWord invalid[] = {
        {VIDEO_BLIT_QUEUE, CONS32_BLIT_SCRATCH_BASE + 2},
        {VIDEO_BLIT_QUEUE, CONS32_BLIT_SCRATCH_BASE + CONS32_BLIT_SCRATCH_BYTES - 44},
        {VIDEO_BLIT_QUEUE, CONS32_GFX_BASE},
        {VIDEO_BLIT_QUEUE_CONTROL, 2},
        {VIDEO_BLIT_QUEUE_STATUS, 8},         /* Reserved bit 3. */
        {VIDEO_BLIT_QUEUE_STATUS, 0x100},     /* Reserved bits 15:8. */
        {VIDEO_BLIT_QUEUE_STATUS, 8 << 4},    /* Result 8. */
        {VIDEO_BLIT_QUEUE_STATUS, 2},         /* Waiting without running. */
        {VIDEO_BLIT_QUEUE_STATUS, 4},         /* Cancelling without running. */
        {VIDEO_BLIT_QUEUE_STATUS, 7},         /* Cancelling while waiting. */
        {VIDEO_BLIT_QUEUE_STATUS, 1},         /* Running with no entry and no next descriptor. */
        {VIDEO_BLIT_QUEUE_NEXT, DESCRIPTOR},  /* A next descriptor with no queue. */
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    video_write(state, VIDEO_BLIT_QUEUE, DESCRIPTOR);
    video_write(state, VIDEO_BLIT_QUEUE_CONTROL, 1);
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, 0xffff0070);
    video_extension_write(state, VIDEO_BLIT_EDGES, VIDEO_BLIT_MAX_EDGES + 48);
    reject_queue_words(state, invalid, sizeof(invalid) / sizeof(invalid[0]));
}

static void queue_valid_checks_waiting_and_between_entries(uint8_t *state)
{
    static const BadQueueWord waiting[] = {
        {VIDEO_BLIT_QUEUE_NEXT, 0},
        {VIDEO_BLIT_QUEUE_NEXT, DESCRIPTOR + 1},
    };
    static const BadQueueWord between[] = {
        {VIDEO_BLIT_QUEUE_NEXT, 0},
        {VIDEO_BLIT_QUEUE_STATUS, 5}, /* A cancel with no entry in flight has already ended it. */
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, 3);
    video_write(state, VIDEO_BLIT_QUEUE_NEXT, DESCRIPTOR);
    reject_queue_words(state, waiting, sizeof(waiting) / sizeof(waiting[0]));

    /* A waiting queue has no blit in flight: the engine was idle when it was accepted. */
    video_extension_write(state, VIDEO_BLIT_EDGES, 48);
    video_extension_write(state, VIDEO_BLIT_REMAINING, 10);
    assert(cons32_devices_valid(state) == 0);
    video_extension_write(state, VIDEO_BLIT_REMAINING, 0);

    video_write(state, VIDEO_BLIT_QUEUE_STATUS, 0x30001);
    reject_queue_words(state, between, sizeof(between) / sizeof(between[0]));
}

/* An 8 x 8 fill of the 640 draw page in flight in a queue: 160 + 48 edges. */
static void queue_valid_checks_entry_edges(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, 0x20001);
    video_extension_write(state, VIDEO_BUFFER_FRONT, 1);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_640_PAGE0);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_STRIDE, 640);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SIZE, 0x80008);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_COMMAND, 0xaa02);
    video_extension_write(state, VIDEO_BLIT_EDGES, 208);
    video_extension_write(state, VIDEO_BLIT_REMAINING, 100);
    assert(cons32_devices_valid(state) == 1);
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, 0x20005); /* Cancelling with an entry in flight. */
    assert(cons32_devices_valid(state) == 1);

    /* Outside a queue the same countdown needs BLIT_EDGES equal to the cost alone. */
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, 0x20000);
    assert(cons32_devices_valid(state) == 0);
    video_extension_write(state, VIDEO_BLIT_EDGES, 160);
    assert(cons32_devices_valid(state) == 1);
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, 0x20001);
    assert(cons32_devices_valid(state) == 0);

    /* An empty entry is the descriptor read alone and has no active operation. */
    video_extension_write(state, VIDEO_BLIT_EDGES, 48);
    video_extension_write(state, VIDEO_BLIT_REMAINING, 48);
    assert(cons32_devices_valid(state) == 0);
    for (uint32_t word = VIDEO_BLIT_ACTIVE_SRC; word <= VIDEO_BLIT_ACTIVE_COMMAND; word++) {
        video_extension_write(state, (enum video_extension_word)word, 0);
    }
    assert(cons32_devices_valid(state) == 1);
    video_extension_write(state, VIDEO_BLIT_EDGES, 47);
    assert(cons32_devices_valid(state) == 0);
}

void test_video_queue_valid(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    queue_valid_checks_idle_words(state);
    queue_valid_checks_waiting_and_between_entries(state);
    queue_valid_checks_entry_edges(state);
    free(state);
}
