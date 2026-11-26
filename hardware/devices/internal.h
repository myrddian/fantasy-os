#ifndef CONS32_DEVICES_INTERNAL_H
#define CONS32_DEVICES_INTERNAL_H

#include "cons32_devices.h"

#include <stdbool.h>

enum register_index {
    TIMER0 = 0,
    TIMER1 = 3,
    INPUT_HEAD = 6,
    INPUT_COUNT,
    INPUT_DROPPED,
    MAIL_FLAGS,
    MAIL_IN,
    MAIL_OUT,
    DISK_LBA,
    DISK_STATUS,
    DISK_WAIT,
    DISK_COMMAND,
    AUDIO_DIVIDER,
    AUDIO_COUNT,
    AUDIO_HEAD,
    MODE,
    CURSOR,
    CURSOR_STYLE,
    INPUT_FIFO = 32,
    VOICES = 64,
    PCM = 88
};

#define REGISTER_OFFSET (CONS32_FONT_OFFSET + CONS32_FONT_BYTES)
#define SECTOR_OFFSET (CONS32_FRAME_BYTES + UINT32_C(1024))
#define INPUT_CAPACITY UINT32_C(32)
#define VOICE_COUNT UINT32_C(8)
#define AUDIO_CLOCK_DIVIDER UINT32_C(500)
#define DISK_CLOCKS UINT32_C(32)
#define BUS_FAILURE (CONS32_BUS_READY | CONS32_BUS_ERROR)
#define TEXT_MODES UINT32_C(3)
#define CURSOR_STYLE_RESET UINT32_C(0xfe03)

static inline uint32_t le_read(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 |
           (uint32_t)data[3] << 24;
}

static inline uint32_t reg_read(const uint8_t *state, uint32_t index)
{
    return le_read(state + REGISTER_OFFSET + 4 * index);
}

static inline void reg_write(uint8_t *state, uint32_t index, uint32_t value)
{
    uint8_t *data = state + REGISTER_OFFSET + 4 * index;
    for (uint32_t lane = 0; lane < 4; lane++) {
        data[lane] = (uint8_t)(value >> (8 * lane));
    }
}

/* Text plane and boot font (text.c). */
void text_reset(uint8_t *state);
uint64_t text_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data);

#endif
