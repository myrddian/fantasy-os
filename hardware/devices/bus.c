#include "sound_internal.h"
#include "video_extension_internal.h"
#include "video_internal.h"

#include <stddef.h>

#define PALETTE_BASE UINT32_C(0xf0050000)
#define INPUT_BASE UINT32_C(0xf0051000)
#define TIMER_BASE UINT32_C(0xf0052000)
#define DISK_BASE UINT32_C(0xf0054000)
#define MAIL_BASE UINT32_C(0xf0055000)
#define TEXT_BASE UINT32_C(0xf0056000)
#define TEXT_RAM_BASE UINT32_C(0xf0057000)
#define FONT_RAM_BASE UINT32_C(0xf0059000)
#define IRQ_BASE UINT32_C(0xf005a000)
#define RAM_SIZE_BASE UINT32_C(0xf005d000)

uint64_t device_bus_reply(uint64_t reply, uint32_t profile, bool write, uint32_t lanes)
{
    if (!(reply & CONS32_BUS_REFUSED)) {
        return reply;
    }
    if (profile != CONS32_BUS_PROFILE_V5_1) {
        return BUS_FAILURE;
    }
    if (!write) {
        for (uint32_t lane = 0; lane < 4; lane++) {
            if (lanes & (1u << lane)) {
                reply |= UINT32_C(0xff) << (8 * lane);
            }
        }
    }
    return reply;
}

uint64_t device_transfer_bytes(uint8_t *bytes, bool write, uint32_t data, uint32_t lanes)
{
    if (write) {
        for (uint32_t lane = 0; lane < 4; lane++) {
            if (lanes & (1u << lane)) {
                bytes[lane] = (uint8_t)(data >> (8 * lane));
            }
        }
        return CONS32_BUS_READY;
    }

    uint32_t value = 0;
    for (uint32_t lane = 0; lane < 4; lane++) {
        if (lanes & (1u << lane)) {
            value |= (uint32_t)bytes[lane] << (8 * lane);
        }
    }
    return CONS32_BUS_READY | value;
}

static uint64_t input_read(uint8_t *state, uint32_t offset)
{
    uint32_t count = reg_read(state, INPUT_COUNT);
    switch (offset) {
    case 0:
        return CONS32_BUS_READY | count;
    case 4: {
        if (count == 0) {
            return CONS32_BUS_READY;
        }
        uint32_t head = reg_read(state, INPUT_HEAD);
        uint32_t value = reg_read(state, INPUT_FIFO + head);
        reg_write(state, INPUT_HEAD, (head + 1) % INPUT_CAPACITY);
        reg_write(state, INPUT_COUNT, count - 1);
        return CONS32_BUS_READY | value;
    }
    case 8:
        return CONS32_BUS_READY | reg_read(state, INPUT_DROPPED);
    default:
        return BUS_FAILURE;
    }
}

static uint64_t timer_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)
{
    uint32_t timer = 3 * (offset / 16);
    uint32_t field = (offset % 16) / 4;
    if (field == 3) {
        return BUS_FAILURE;
    }
    if (write && field == 1) {
        return BUS_REFUSAL(DIRECTION);
    }
    if (!write) {
        return CONS32_BUS_READY | reg_read(state, timer + field);
    }
    if (field == 0) {
        reg_write(state, timer, data);
        reg_write(state, timer + 1, data);
    }
    reg_write(state, timer + 2, 0);
    return CONS32_BUS_READY;
}

static uint64_t disk_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)
{
    uint32_t status = reg_read(state, DISK_STATUS);
    if (!write) {
        switch (offset) {
        case 512:
            return CONS32_BUS_READY | reg_read(state, DISK_LBA);
        case 516:
            return CONS32_BUS_READY | status;
        case 524:
            return CONS32_BUS_READY | CONS32_SECTOR_COUNT;
        default:
            return BUS_REFUSAL(DIRECTION);
        }
    }

    if (offset == 516 || offset == 524) {
        return BUS_REFUSAL(DIRECTION);
    }
    if (offset == 520 && data > 2) {
        return BUS_REFUSAL(VALUE);
    }
    if (status == 1) {
        return BUS_REFUSAL(BUSY);
    }
    if (offset == 512) {
        reg_write(state, DISK_LBA, data);
    } else {
        if (data == 0) {
            reg_write(state, DISK_STATUS, 0);
        } else if (reg_read(state, DISK_LBA) >= CONS32_SECTOR_COUNT) {
            reg_write(state, DISK_STATUS, 3);
            irq_raise(state, IRQ_DISK);
        } else {
            reg_write(state, DISK_STATUS, 1);
            reg_write(state, DISK_COMMAND, data);
            reg_write(state, DISK_WAIT, DISK_CLOCKS);
        }
    }
    return CONS32_BUS_READY;
}

static uint64_t mail_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)
{
    uint32_t flags = reg_read(state, MAIL_FLAGS);
    if (!write && offset == 0) {
        return CONS32_BUS_READY | flags;
    }
    if (!write && offset == 4) {
        if (!(flags & 1)) {
            return CONS32_BUS_READY;
        }
        reg_write(state, MAIL_FLAGS, flags & ~UINT32_C(1));
        return CONS32_BUS_READY | reg_read(state, MAIL_IN);
    }
    if (write && offset == 8) {
        if (flags & 2) {
            return BUS_REFUSAL(FULL);
        }
        reg_write(state, MAIL_OUT, data);
        reg_write(state, MAIL_FLAGS, flags | 2);
        return CONS32_BUS_READY;
    }
    return BUS_REFUSAL(DIRECTION);
}

/* Returns the byte storage behind a window that supports byte lanes, or NULL. */
static uint8_t *buffer_window(uint8_t *state, uint32_t address)
{
    if (address >= PALETTE_BASE && address < PALETTE_BASE + 1024) {
        return state + CONS32_PALETTE_OFFSET + (address - PALETTE_BASE);
    }
    if (address >= TEXT_RAM_BASE && address < TEXT_RAM_BASE + CONS32_TEXT_BYTES) {
        return state + CONS32_TEXT_OFFSET + (address - TEXT_RAM_BASE);
    }
    if (address >= FONT_RAM_BASE && address < FONT_RAM_BASE + CONS32_FONT_BYTES) {
        return state + CONS32_FONT_OFFSET + (address - FONT_RAM_BASE);
    }
    return NULL;
}

static bool word_register_mapped(const uint8_t *state, uint32_t address)
{
    if (address == RAM_SIZE_BASE ||
        (address >= TEXT_BASE && address <= TEXT_BASE + 8) ||
        (address >= IRQ_BASE && address <= IRQ_BASE + 8) ||
        (address >= INPUT_BASE && address <= INPUT_BASE + 8) ||
        (address >= TIMER_BASE && address < TIMER_BASE + 32 && address % 16 != 12) ||
        (address >= DISK_BASE + 512 && address <= DISK_BASE + 524) ||
        (address >= MAIL_BASE && address <= MAIL_BASE + 8)) {
        return true;
    }
    if (address >= CONS32_SOUND_BASE && address < CONS32_SOUND_BASE + 0x1000) {
        return sound_register_mapped(address - CONS32_SOUND_BASE);
    }
    if (address >= CONS32_VIDEO_BASE && address < CONS32_VIDEO_BASE + 0x300) {
        return video_register_mapped(state, address - CONS32_VIDEO_BASE);
    }
    return false;
}

static uint64_t device_access(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                              uint32_t lanes)
{
    if (command == CONS32_BUS_IDLE) {
        return 0;
    }
    if ((address & 3u) || lanes == 0 || lanes > 15 ||
        (command != CONS32_BUS_READ && command != CONS32_BUS_WRITE)) {
        return BUS_FAILURE;
    }

    bool write = command == CONS32_BUS_WRITE;
    if (address >= CONS32_MMIO_BASE && address < CONS32_MMIO_BASE + CONS32_FRAME_BYTES) {
        enum video_surface surface = video_raster_surface(state, false, false);
        return video_surface_transfer(state, surface, address - CONS32_MMIO_BASE, write, data,
                                      lanes);
    }
    uint8_t *window = buffer_window(state, address);
    if (window != NULL) {
        return device_transfer_bytes(window, write, data, lanes);
    }
    if (address >= DISK_BASE && address < DISK_BASE + CONS32_SECTOR_BYTES) {
        if (reg_read(state, DISK_STATUS) == 1) {
            return BUS_REFUSAL(BUSY);
        }
        return device_transfer_bytes(state + SECTOR_OFFSET + (address - DISK_BASE), write, data,
                                     lanes);
    }
    if (lanes != 15) {
        return word_register_mapped(state, address) ? BUS_REFUSAL(WIDTH) : BUS_FAILURE;
    }
    if (address >= RAM_SIZE_BASE && address < RAM_SIZE_BASE + 0x1000) {
        return ram_size_register_access(state, address - RAM_SIZE_BASE, write);
    }
    if (address >= TEXT_BASE && address <= TEXT_BASE + 8) {
        return text_register_access(state, address - TEXT_BASE, write, data);
    }
    if (address >= IRQ_BASE && address <= IRQ_BASE + 8) {
        return irq_register_access(state, address - IRQ_BASE, write, data);
    }
    if (address >= INPUT_BASE && address <= INPUT_BASE + 8) {
        return write ? BUS_REFUSAL(DIRECTION) : input_read(state, address - INPUT_BASE);
    }
    if (address >= TIMER_BASE && address < TIMER_BASE + 32) {
        return timer_access(state, address - TIMER_BASE, write, data);
    }
    if (address >= CONS32_SOUND_BASE && address < CONS32_SOUND_BASE + 0x1000) {
        return sound_register_access(state, address - CONS32_SOUND_BASE, write, data);
    }
    if (address >= CONS32_VIDEO_BASE && address < CONS32_VIDEO_BASE + 0x300) {
        return video_register_access(state, address - CONS32_VIDEO_BASE, write, data);
    }
    if (address >= DISK_BASE + 512 && address <= DISK_BASE + 524) {
        return disk_access(state, address - DISK_BASE, write, data);
    }
    if (address >= MAIL_BASE && address <= MAIL_BASE + 8) {
        return mail_access(state, address - MAIL_BASE, write, data);
    }
    return BUS_FAILURE;
}

uint64_t cons32_devices_bus_profile(uint8_t *state, uint32_t command, uint32_t address,
                                    uint32_t data, uint32_t lanes, uint32_t profile)
{
    uint64_t reply = device_access(state, command, address, data, lanes);
    return device_bus_reply(reply, profile, command == CONS32_BUS_WRITE, lanes);
}

uint64_t cons32_devices_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                            uint32_t lanes)
{
    return cons32_devices_bus_profile(state, command, address, data, lanes,
                                      CONS32_BUS_PROFILE_LEGACY);
}
