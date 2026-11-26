#ifndef CONS32_VIDEO_TEST_H
#define CONS32_VIDEO_TEST_H

#include "cons32_devices.h"

static inline uint64_t vaccess(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                               uint32_t lanes)
{
    if (address < CONS32_GFX_BASE) {
        return cons32_devices_bus(state, command, address, data, lanes);
    }
    return cons32_video_bus(state, command, address, data, lanes, 1);
}

static inline uint64_t vwrite(uint8_t *state, uint32_t address, uint32_t value)
{
    return vaccess(state, CONS32_BUS_WRITE, address, value, 15);
}

static inline uint64_t vread(uint8_t *state, uint32_t address)
{
    return vaccess(state, CONS32_BUS_READ, address, 0, 15);
}

static inline uint64_t vbyte(uint8_t *state, uint32_t address, uint8_t value)
{
    uint32_t lane = address & 3;
    return vaccess(state, CONS32_BUS_WRITE, address - lane, (uint32_t)value << (8 * lane),
                   1u << lane);
}

#endif
