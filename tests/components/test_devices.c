#include "cons32_devices.h"

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#define FRAME UINT32_C(0xf0000000)
#define PALETTE UINT32_C(0xf0050000)
#define INPUT UINT32_C(0xf0051000)
#define TIMERS UINT32_C(0xf0052000)
#define AUDIO UINT32_C(0xf0053000)
#define DISK UINT32_C(0xf0054000)
#define MAIL UINT32_C(0xf0055000)
#define MODE UINT32_C(0xf0056000)
#define CURSOR UINT32_C(0xf0056004)
#define CURSOR_STYLE UINT32_C(0xf0056008)
#define TEXT UINT32_C(0xf0057000)
#define FONT UINT32_C(0xf0059000)
#define FAILURE (CONS32_BUS_READY | CONS32_BUS_ERROR)

static uint64_t read_word(uint8_t *state, uint32_t address)
{
    return cons32_devices_bus(state, CONS32_BUS_READ, address, 0, 15);
}

static uint64_t write_word(uint8_t *state, uint32_t address, uint32_t value)
{
    return cons32_devices_bus(state, CONS32_BUS_WRITE, address, value, 15);
}

static void tick(uint8_t *state, uint32_t clocks)
{
    for (uint32_t i = 0; i < clocks; i++) {
        cons32_devices_tick(state);
    }
}

static void test_video(uint8_t *state)
{
    assert(read_word(state, FRAME) == CONS32_BUS_READY);
    assert(read_word(state, PALETTE + 4 * 224) == (CONS32_BUS_READY | 0x00ff0000));
    assert(write_word(state, PALETTE + 4, 0x00abcdef) == CONS32_BUS_READY);
    assert(read_word(state, PALETTE + 4) == (CONS32_BUS_READY | 0x00abcdef));
    uint32_t last_word = FRAME + CONS32_FRAME_BYTES - 4;
    assert(cons32_devices_bus(state, CONS32_BUS_WRITE, last_word, 0x12345678, 5) ==
           CONS32_BUS_READY);
    assert(read_word(state, last_word) == (CONS32_BUS_READY | 0x00340078));
    assert(read_word(state, last_word + 4) == FAILURE);
    assert(write_word(state, FRAME + 1, 0) == FAILURE);
}

static void test_input_and_mail(uint8_t *state)
{
    for (uint32_t i = 0; i < 32; i++) {
        assert(cons32_input_push(state, 0x01010000 | i));
    }
    assert(!cons32_input_push(state, 0xff));
    assert(read_word(state, INPUT) == (CONS32_BUS_READY | 32));
    assert(read_word(state, INPUT + 8) == (CONS32_BUS_READY | 1));
    assert(cons32_devices_bus(state, CONS32_BUS_READ, INPUT + 4, 0, 1) == FAILURE);
    assert(read_word(state, INPUT + 4) == (CONS32_BUS_READY | 0x01010000));
    assert(cons32_input_push(state, 0x06000001));
    for (uint32_t i = 1; i < 32; i++) {
        assert(read_word(state, INPUT + 4) == (CONS32_BUS_READY | 0x01010000 | i));
    }
    assert(read_word(state, INPUT + 4) == (CONS32_BUS_READY | 0x06000001));
    assert(read_word(state, INPUT + 4) == CONS32_BUS_READY);

    uint32_t word = UINT32_MAX;
    assert(!cons32_mail_receive(state, &word));
    assert(cons32_mail_send(state, 0));
    assert(!cons32_mail_send(state, 77));
    assert(write_word(state, MAIL + 8, 0x12345678) == CONS32_BUS_READY);
    assert(write_word(state, MAIL + 8, 44) == FAILURE);
    assert(read_word(state, MAIL) == (CONS32_BUS_READY | 3));
    assert(read_word(state, MAIL + 4) == CONS32_BUS_READY);
    assert(read_word(state, MAIL) == (CONS32_BUS_READY | 2));
    assert(cons32_mail_receive(state, &word) && word == 0x12345678);
    assert(read_word(state, MAIL) == CONS32_BUS_READY);
}

static void test_timers(uint8_t *state)
{
    assert(write_word(state, TIMERS, 2) == CONS32_BUS_READY);
    assert(write_word(state, TIMERS + 16, 5) == CONS32_BUS_READY);
    tick(state, 1);
    assert(read_word(state, TIMERS + 4) == (CONS32_BUS_READY | 1));
    assert(read_word(state, TIMERS + 8) == CONS32_BUS_READY);
    tick(state, 1);
    assert(read_word(state, TIMERS + 4) == (CONS32_BUS_READY | 2));
    assert(read_word(state, TIMERS + 8) == (CONS32_BUS_READY | 1));
    assert(read_word(state, TIMERS + 20) == (CONS32_BUS_READY | 3));
    assert(write_word(state, TIMERS + 8, 0) == CONS32_BUS_READY);
    assert(read_word(state, TIMERS + 8) == CONS32_BUS_READY);
    assert(write_word(state, TIMERS, 0) == CONS32_BUS_READY);
    tick(state, 5);
    assert(read_word(state, TIMERS + 8) == CONS32_BUS_READY);
    assert(read_word(state, TIMERS + 24) == (CONS32_BUS_READY | 1));
}

static void test_disk(uint8_t *state)
{
    assert(write_word(state, DISK, 0x12345678) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 512, 255) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 2) == CONS32_BUS_READY);
    assert(read_word(state, DISK) == FAILURE);
    assert(write_word(state, DISK + 512, 0) == FAILURE);
    tick(state, 31);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 1));
    assert(state[CONS32_DISK_OFFSET + 255 * 512] == 0);
    tick(state, 1);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 2));
    cons32_devices_reset(state);
    assert(read_word(state, DISK) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 512, 255) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    tick(state, 32);
    assert(read_word(state, DISK) == (CONS32_BUS_READY | 0x12345678));
}

static void test_disk_last_sector(uint8_t *state)
{
    cons32_devices_reset(state);
    assert(write_word(state, DISK + 512, 16383) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    tick(state, 32);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 2));
    assert(write_word(state, DISK + 512, 16384) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 3));
}

static void test_audio(uint8_t *state)
{
    for (uint32_t voice = 0; voice < 8; voice++) {
        assert(write_word(state, AUDIO + 8 * voice, 16000) == CONS32_BUS_READY);
        assert(write_word(state, AUDIO + 8 * voice + 4, 255) == CONS32_BUS_READY);
    }
    assert(write_word(state, AUDIO, 16001) == FAILURE);
    assert(write_word(state, AUDIO + 4, 256) == FAILURE);
    int16_t samples[2];
    tick(state, 499);
    assert(cons32_audio_read(state, samples, 2) == 0);
    tick(state, 501);
    assert(cons32_audio_read(state, samples, 2) == 2);
    assert(samples[0] == -32640 && samples[1] == 32640);
    assert(cons32_audio_read(state, samples, 2) == 0);
}

static uint64_t write_lanes(uint8_t *state, uint32_t address, uint32_t value, uint32_t lanes)
{
    return cons32_devices_bus(state, CONS32_BUS_WRITE, address, value, lanes);
}

static void test_text_registers(uint8_t *state)
{
    cons32_devices_reset(state);
    assert(read_word(state, MODE) == CONS32_BUS_READY);
    assert(read_word(state, CURSOR) == CONS32_BUS_READY);
    assert(read_word(state, CURSOR_STYLE) == (CONS32_BUS_READY | 0xfe03));
    assert(write_word(state, MODE, 2) == CONS32_BUS_READY);
    assert(read_word(state, MODE) == (CONS32_BUS_READY | 2));
    assert(write_word(state, MODE, 3) == FAILURE);
    assert(read_word(state, MODE) == (CONS32_BUS_READY | 2));
    assert(write_lanes(state, MODE, 1, 1) == FAILURE);
    assert(cons32_devices_bus(state, CONS32_BUS_READ, MODE, 0, 3) == FAILURE);
    assert(write_word(state, MODE + 1, 1) == FAILURE);
    assert(write_word(state, CURSOR, 0xabcd1234) == CONS32_BUS_READY);
    assert(read_word(state, CURSOR) == (CONS32_BUS_READY | 0x1234));
    assert(write_word(state, CURSOR_STYLE, 0xffff0102) == CONS32_BUS_READY);
    assert(read_word(state, CURSOR_STYLE) == (CONS32_BUS_READY | 0x0102));
    assert(read_word(state, MODE + 12) == FAILURE);
    assert(write_word(state, MODE + 0xffc, 0) == FAILURE);
    assert(cons32_devices_valid(state));
}

static void test_text_ram_and_font_bus(uint8_t *state)
{
    cons32_devices_reset(state);
    /* Reset fills every cell with the pair 20 07, which reads as 0x07200720. */
    assert(read_word(state, TEXT) == (CONS32_BUS_READY | 0x07200720));
    assert(read_word(state, TEXT + 4796) == (CONS32_BUS_READY | 0x07200720));
    assert(read_word(state, TEXT + 4800) == FAILURE);
    assert(write_word(state, TEXT + 4800, 0) == FAILURE);

    /* Byte lanes: lane 0 is the character, lane 1 the attribute of the even cell. */
    assert(write_lanes(state, TEXT, 0x00001e41, 3) == CONS32_BUS_READY);
    assert(read_word(state, TEXT) == (CONS32_BUS_READY | 0x07201e41));
    assert(write_lanes(state, TEXT, 0x00550000, 4) == CONS32_BUS_READY);
    assert(read_word(state, TEXT) == (CONS32_BUS_READY | 0x07551e41));
    assert(cons32_devices_bus(state, CONS32_BUS_READ, TEXT, 0, 8) == (CONS32_BUS_READY | 0x07000000));
    assert(write_lanes(state, TEXT + 4796, 0x99000000, 8) == CONS32_BUS_READY);
    assert(read_word(state, TEXT + 4796) == (CONS32_BUS_READY | 0x99200720));

    /* Glyph 0x20 is all zero. Glyph 0x41 has some set rows. */
    for (uint32_t row = 0; row < 16; row += 4) {
        assert(read_word(state, FONT + 16 * 0x20 + row) == CONS32_BUS_READY);
    }
    uint32_t seen = 0;
    for (uint32_t row = 0; row < 16; row += 4) {
        seen |= (uint32_t)(read_word(state, FONT + 16 * 0x41 + row) & 0xffffffff);
    }
    assert(seen != 0);

    /* Font RAM is writable by bytes and words, and the last byte is addressable. */
    assert(write_word(state, FONT + 16 * 0x20, 0x01020304) == CONS32_BUS_READY);
    assert(read_word(state, FONT + 16 * 0x20) == (CONS32_BUS_READY | 0x01020304));
    assert(write_lanes(state, FONT + 4092, 0xaa000000, 8) == CONS32_BUS_READY);
    assert((read_word(state, FONT + 4092) & 0xff000000) == 0xaa000000);
    assert(read_word(state, FONT + 4096) == FAILURE);

    /* Reset restores the boot font and the blank text plane. */
    cons32_devices_reset(state);
    assert(read_word(state, FONT + 16 * 0x20) == CONS32_BUS_READY);
    assert(read_word(state, TEXT) == (CONS32_BUS_READY | 0x07200720));
    assert(read_word(state, MODE) == CONS32_BUS_READY);
}

int main(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    cons32_devices_reset(state);
    test_video(state);
    test_input_and_mail(state);
    test_timers(state);
    test_disk(state);
    test_disk_last_sector(state);
    cons32_devices_reset(state);
    test_audio(state);
    test_text_registers(state);
    test_text_ram_and_font_bus(state);
    assert(cons32_devices_valid(state));
    free(state);
    puts("Peripheral register, timing and queue tests passed");
    return 0;
}
