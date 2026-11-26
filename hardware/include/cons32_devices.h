#ifndef CONS32_DEVICES_H
#define CONS32_DEVICES_H

#include "cons32.h"

#define CONS32_MMIO_BASE UINT32_C(0xf0000000)
#define CONS32_MMIO_END UINT32_C(0xf0060000)
#define CONS32_SCREEN_WIDTH UINT32_C(640)
#define CONS32_SCREEN_HEIGHT UINT32_C(480)
#define CONS32_FRAME_BYTES (CONS32_SCREEN_WIDTH * CONS32_SCREEN_HEIGHT)
#define CONS32_PALETTE_OFFSET CONS32_FRAME_BYTES
#define CONS32_SECTOR_BYTES UINT32_C(512)
#define CONS32_SECTOR_COUNT UINT32_C(16384)
#define CONS32_DISK_BYTES (CONS32_SECTOR_BYTES * CONS32_SECTOR_COUNT)
#define CONS32_DISK_OFFSET (CONS32_FRAME_BYTES + UINT32_C(1024) + CONS32_SECTOR_BYTES)
#define CONS32_TEXT_OFFSET (CONS32_DISK_OFFSET + CONS32_DISK_BYTES)
#define CONS32_TEXT_COLUMNS UINT32_C(80)
#define CONS32_TEXT_ROWS UINT32_C(30)
#define CONS32_TEXT_BYTES (2 * CONS32_TEXT_COLUMNS * CONS32_TEXT_ROWS)
#define CONS32_FONT_OFFSET (CONS32_TEXT_OFFSET + CONS32_TEXT_BYTES)
#define CONS32_FONT_BYTES UINT32_C(4096)
#define CONS32_SAMPLE_RATE UINT32_C(32000)
#define CONS32_SAMPLE_CAPACITY UINT32_C(4096)
#define CONS32_DEVICE_BYTES                                                                        \
    (CONS32_FONT_OFFSET + CONS32_FONT_BYTES + UINT32_C(352) + 2 * CONS32_SAMPLE_CAPACITY)

/* Device state is a canonical byte array of CONS32_DEVICE_BYTES bytes. */
void cons32_devices_reset(uint8_t *state);
uint32_t cons32_devices_valid(const uint8_t *state);
void cons32_devices_tick(uint8_t *state);
/* The CPU IRQ level: 1 when PENDING & ENABLE is non-zero. Call after a device tick. */
uint32_t cons32_devices_irq(const uint8_t *state);
uint64_t cons32_devices_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                            uint32_t lanes);
uint32_t cons32_input_push(uint8_t *state, uint32_t event);
uint32_t cons32_mail_send(uint8_t *state, uint32_t word);
uint32_t cons32_mail_receive(uint8_t *state, uint32_t *word);
uint32_t cons32_audio_read(uint8_t *state, int16_t *samples, uint32_t capacity);

#endif
