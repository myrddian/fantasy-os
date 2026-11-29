#include "video_blit.h"

#include "video_internal.h"

/* The descriptor queue, peripherals v11 (ADR 0031 §3). A small fetch machine in front of the
 * register file: on each admission edge it reads one descriptor from scratch through the Blitter's
 * own port, loads the argument registers and admits the entry under the START rules. */

#define QUEUE_RUNNING UINT32_C(1)
#define QUEUE_WAITING UINT32_C(2)
#define QUEUE_CANCELLING UINT32_C(4)
#define QUEUE_FLAGS (QUEUE_RUNNING | QUEUE_WAITING | QUEUE_CANCELLING)
#define QUEUE_RESULT_SHIFT 4
#define QUEUE_RESULT_MASK (UINT32_C(0xf) << QUEUE_RESULT_SHIFT)
#define QUEUE_COUNT_MASK UINT32_C(0xffff0000)

enum {
    DESCRIPTOR_WORDS = 12,
    DESCRIPTOR_LOADED = 8, /* Words 0-7 load BLIT_SRC to BLIT_COLOR in order. */
    DESCRIPTOR_COLOR = 7,
    DESCRIPTOR_MODE = 8,
    DESCRIPTOR_END_XY = 9,
    DESCRIPTOR_START = 10,
    DESCRIPTOR_NEXT = 11,
};

static uint32_t queue_status(const uint8_t *state)
{
    return video_read(state, VIDEO_BLIT_QUEUE_STATUS);
}

static uint32_t remaining(const uint8_t *state)
{
    return video_extension_read(state, VIDEO_BLIT_REMAINING);
}

bool video_blit_busy(const uint8_t *state)
{
    return remaining(state) != 0 ||
           (queue_status(state) & (QUEUE_RUNNING | QUEUE_WAITING)) == QUEUE_RUNNING;
}

bool video_blit_status_busy(const uint8_t *state)
{
    return remaining(state) != 0 || (queue_status(state) & QUEUE_RUNNING) != 0;
}

bool video_blit_queue_address_valid(uint32_t address)
{
    return (address & 3) == 0 && address >= CONS32_BLIT_SCRATCH_BASE &&
           address - CONS32_BLIT_SCRATCH_BASE <=
               CONS32_BLIT_SCRATCH_BYTES - VIDEO_BLIT_DESCRIPTOR_BYTES;
}

/* Ends the queue with a result, keeping the count, and raises source 7 once for the queue. */
static void end_queue(uint8_t *state, uint32_t result)
{
    uint32_t count = queue_status(state) & QUEUE_COUNT_MASK;
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, count | result << QUEUE_RESULT_SHIFT);
    video_write(state, VIDEO_BLIT_QUEUE_NEXT, 0);
    irq_raise(state, IRQ_BLIT);
}

/* The values that a write of the same registers, or of BLIT_START, would refuse. */
static bool descriptor_valid(const uint32_t *words)
{
    uint32_t operation = words[DESCRIPTOR_START];
    uint32_t next = words[DESCRIPTOR_NEXT];
    return words[DESCRIPTOR_COLOR] <= 0xff &&
           video_word_valid(VIDEO_BLIT_MODE, words[DESCRIPTOR_MODE]) &&
           operation >= VIDEO_BLIT_COPY && operation <= VIDEO_BLIT_LINE &&
           (next == 0 || video_blit_queue_address_valid(next));
}

/* The admission edge of an entry (ruling B-R2): the whole descriptor is read now, so CPU writes
 * that landed before this edge take effect. */
static void admit_next(uint8_t *state)
{
    uint32_t address = video_read(state, VIDEO_BLIT_QUEUE_NEXT);
    const uint8_t *bytes =
        state + CONS32_BLIT_SCRATCH_OFFSET + (address - CONS32_BLIT_SCRATCH_BASE);
    uint32_t words[DESCRIPTOR_WORDS];
    for (uint32_t i = 0; i < DESCRIPTOR_WORDS; i++) {
        words[i] = le_read(bytes + 4 * i);
    }
    if (!descriptor_valid(words)) {
        end_queue(state, VIDEO_BLIT_QUEUE_INVALID);
        return;
    }

    for (uint32_t i = 0; i < DESCRIPTOR_LOADED; i++) {
        video_extension_write(state, (enum video_extension_word)(VIDEO_BLIT_SRC + i), words[i]);
    }
    video_write(state, VIDEO_BLIT_MODE, words[DESCRIPTOR_MODE]);
    video_write(state, VIDEO_BLIT_END_XY, words[DESCRIPTOR_END_XY]);
    video_write(state, VIDEO_BLIT_QUEUE_NEXT, words[DESCRIPTOR_NEXT]);
    enum video_blit_result result =
        video_blit_issue(state, words[DESCRIPTOR_START], VIDEO_BLIT_DESCRIPTOR_EDGES);
    if (result != VIDEO_BLIT_ACCEPTED) {
        end_queue(state, result);
    }
}

uint64_t video_blit_queue_write(uint8_t *state, uint32_t address)
{
    if (!video_blit_queue_address_valid(address)) {
        return BUS_REFUSAL(VALUE);
    }
    if (video_blit_status_busy(state)) {
        uint32_t current = queue_status(state) & ~QUEUE_RESULT_MASK;
        video_write(state, VIDEO_BLIT_QUEUE_STATUS, current | UINT32_C(1) << QUEUE_RESULT_SHIFT);
        return CONS32_BUS_READY;
    }

    bool wait = (video_read(state, VIDEO_BLIT_QUEUE_CONTROL) & 1) != 0;
    video_write(state, VIDEO_BLIT_QUEUE, address);
    video_write(state, VIDEO_BLIT_QUEUE_NEXT, address);
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, QUEUE_RUNNING | (wait ? QUEUE_WAITING : 0));
    if (!wait) {
        /* The first entry is admitted in the write's bus transaction, as a START is. */
        admit_next(state);
    }
    return CONS32_BUS_READY;
}

void video_blit_queue_fetch(uint8_t *state)
{
    uint32_t flags = queue_status(state) & (QUEUE_RUNNING | QUEUE_WAITING);
    if (flags == QUEUE_RUNNING && remaining(state) == 0) {
        admit_next(state);
    }
}

bool video_blit_queue_retire(uint8_t *state)
{
    uint32_t current = queue_status(state);
    if ((current & QUEUE_RUNNING) == 0) {
        return false;
    }
    /* The count wraps modulo 2^16. */
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, current + (UINT32_C(1) << 16));
    if ((current & QUEUE_CANCELLING) || video_read(state, VIDEO_BLIT_QUEUE_NEXT) == 0) {
        end_queue(state, 0);
    }
    return true;
}

/* Called after the vertical blank has published and serviced flips. The vertical-blank edge is the
 * first entry's admission edge and counts toward its duration. */
void video_blit_queue_vblank(uint8_t *state)
{
    uint32_t current = queue_status(state);
    if ((current & QUEUE_WAITING) == 0) {
        return;
    }
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, current & ~QUEUE_WAITING);
    video_blit_tick(state);
}

/* GRAPHICS_RELEASE: an entry in flight keeps its schedule and the queue ends when it retires. */
void video_blit_queue_release(uint8_t *state)
{
    uint32_t current = queue_status(state);
    if ((current & QUEUE_RUNNING) == 0) {
        return;
    }
    if ((current & QUEUE_WAITING) || remaining(state) == 0) {
        end_queue(state, 0);
        return;
    }
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, current | QUEUE_CANCELLING);
}

bool video_blit_queue_status_valid(uint32_t value)
{
    uint32_t flags = value & QUEUE_FLAGS;
    uint32_t result = (value & QUEUE_RESULT_MASK) >> QUEUE_RESULT_SHIFT;
    bool flags_valid = flags == 0 || flags == QUEUE_RUNNING ||
                       flags == (QUEUE_RUNNING | QUEUE_WAITING) ||
                       flags == (QUEUE_RUNNING | QUEUE_CANCELLING);
    return (value & ~(QUEUE_COUNT_MASK | QUEUE_RESULT_MASK | QUEUE_FLAGS)) == 0 &&
           result <= VIDEO_BLIT_QUEUE_INVALID && flags_valid;
}

/* The words agree with each other and with the countdown. BLIT_EDGES is checked with the blit. */
bool video_blit_queue_valid(const uint8_t *state)
{
    uint32_t flags = queue_status(state) & QUEUE_FLAGS;
    uint32_t next = video_read(state, VIDEO_BLIT_QUEUE_NEXT);
    bool in_flight = remaining(state) != 0;
    if ((flags & QUEUE_RUNNING) == 0) {
        return next == 0;
    }
    if (flags & QUEUE_WAITING) {
        return next != 0 && !in_flight;
    }
    return in_flight || (next != 0 && (flags & QUEUE_CANCELLING) == 0);
}
