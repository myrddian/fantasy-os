#include "video_blit.h"
#include "video_internal.h"

/* The video register page F005C100-F005C1FF, peripherals v11. Registers take aligned full-word
 * accesses. Offsets with no entry are unmapped and answer ERROR in both profiles. */

#define VIDEO_BLIT_MODE_REG UINT32_C(0x100)

bool video_page2_mapped(uint32_t offset)
{
    return offset == VIDEO_BLIT_MODE_REG;
}

bool video_page2_peek(const uint8_t *state, uint32_t offset, uint32_t *value)
{
    if (offset != VIDEO_BLIT_MODE_REG) {
        return false;
    }
    *value = video_read(state, VIDEO_BLIT_MODE);
    return true;
}

uint64_t video_page2_write(uint8_t *state, uint32_t offset, uint32_t value)
{
    if (offset != VIDEO_BLIT_MODE_REG) {
        return BUS_FAILURE;
    }
    if (!video_word_valid(VIDEO_BLIT_MODE, value)) {
        return BUS_REFUSAL(VALUE);
    }
    video_write(state, VIDEO_BLIT_MODE, value);
    return CONS32_BUS_READY;
}
