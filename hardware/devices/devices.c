#include "internal.h"

_Static_assert(REGISTER_OFFSET + 4 * PCM + 2 * CONS32_SAMPLE_CAPACITY == CONS32_DEVICE_BYTES,
               "Canonical device layout size");

void cons32_devices_reset(uint8_t *state)
{
    for (uint32_t i = 0; i < CONS32_DISK_OFFSET; i++) {
        state[i] = 0;
    }
    for (uint32_t i = REGISTER_OFFSET; i < CONS32_DEVICE_BYTES; i++) {
        state[i] = 0;
    }

    /* RGB332 boot palette. The guest may replace any entry. */
    for (uint32_t i = 0; i < 256; i++) {
        uint8_t *entry = state + CONS32_PALETTE_OFFSET + 4 * i;
        entry[2] = (uint8_t)((i >> 5) * 255 / 7);
        entry[1] = (uint8_t)((i >> 2 & 7) * 255 / 7);
        entry[0] = (uint8_t)((i & 3) * 255 / 3);
    }
    text_reset(state);
}

uint32_t cons32_devices_valid(const uint8_t *state)
{
    uint32_t status = reg_read(state, DISK_STATUS);
    uint32_t remaining = reg_read(state, DISK_WAIT);
    uint32_t command = reg_read(state, DISK_COMMAND);
    if (reg_read(state, INPUT_HEAD) >= INPUT_CAPACITY ||
        reg_read(state, INPUT_COUNT) > INPUT_CAPACITY || reg_read(state, MAIL_FLAGS) > 3 ||
        reg_read(state, AUDIO_COUNT) > CONS32_SAMPLE_CAPACITY ||
        reg_read(state, AUDIO_HEAD) >= CONS32_SAMPLE_CAPACITY ||
        reg_read(state, AUDIO_DIVIDER) >= AUDIO_CLOCK_DIVIDER || status > 3 ||
        reg_read(state, MODE) >= TEXT_MODES || reg_read(state, CURSOR) > 0xffff ||
        reg_read(state, CURSOR_STYLE) > 0xffff || reg_read(state, IRQ_PENDING) > IRQ_MASK ||
        reg_read(state, IRQ_ENABLE) > IRQ_MASK || remaining > DISK_CLOCKS || command > 2 ||
        ((status == 1) != (remaining != 0)) ||
        (status == 1 && (command == 0 || reg_read(state, DISK_LBA) >= CONS32_SECTOR_COUNT))) {
        return 0;
    }
    for (uint32_t index = IRQ_RESERVED_FIRST; index <= IRQ_RESERVED_LAST; index++) {
        if (reg_read(state, index) != 0) {
            return 0;
        }
    }
    for (uint32_t voice = 0; voice < VOICE_COUNT; voice++) {
        uint32_t index = VOICES + 3 * voice;
        if (reg_read(state, index) > CONS32_SAMPLE_RATE / 2 || reg_read(state, index + 1) > 255 ||
            reg_read(state, index + 2) >= CONS32_SAMPLE_RATE) {
            return 0;
        }
    }
    for (uint32_t timer = TIMER0; timer <= TIMER1; timer += 3) {
        if (reg_read(state, timer + 1) > reg_read(state, timer) || reg_read(state, timer + 2) > 1) {
            return 0;
        }
    }
    return 1;
}

uint32_t cons32_input_push(uint8_t *state, uint32_t event)
{
    uint32_t count = reg_read(state, INPUT_COUNT);
    if (count == INPUT_CAPACITY) {
        uint32_t dropped = reg_read(state, INPUT_DROPPED);
        if (dropped != UINT32_MAX) {
            reg_write(state, INPUT_DROPPED, dropped + 1);
        }
        return 0;
    }
    uint32_t slot = (reg_read(state, INPUT_HEAD) + count) % INPUT_CAPACITY;
    reg_write(state, INPUT_FIFO + slot, event);
    reg_write(state, INPUT_COUNT, count + 1);
    return 1;
}

uint32_t cons32_mail_send(uint8_t *state, uint32_t word)
{
    uint32_t flags = reg_read(state, MAIL_FLAGS);
    if (flags & 1) {
        return 0;
    }
    reg_write(state, MAIL_IN, word);
    reg_write(state, MAIL_FLAGS, flags | 1);
    return 1;
}

uint32_t cons32_mail_receive(uint8_t *state, uint32_t *word)
{
    uint32_t flags = reg_read(state, MAIL_FLAGS);
    if (!(flags & 2)) {
        return 0;
    }
    *word = reg_read(state, MAIL_OUT);
    reg_write(state, MAIL_FLAGS, flags & ~UINT32_C(2));
    return 1;
}

static void tick_timers(uint8_t *state)
{
    for (uint32_t timer = TIMER0; timer <= TIMER1; timer += 3) {
        uint32_t remaining = reg_read(state, timer + 1);
        if (remaining == 0) {
            continue;
        }
        if (remaining == 1) {
            reg_write(state, timer + 2, 1);
            irq_raise(state, timer == TIMER0 ? IRQ_TIMER0 : IRQ_TIMER1);
            remaining = reg_read(state, timer);
        } else {
            remaining--;
        }
        reg_write(state, timer + 1, remaining);
    }
}

static void tick_disk(uint8_t *state)
{
    uint32_t remaining = reg_read(state, DISK_WAIT);
    if (remaining == 0) {
        return;
    }
    reg_write(state, DISK_WAIT, remaining - 1);
    if (remaining != 1) {
        return;
    }
    uint8_t *sector = state + SECTOR_OFFSET;
    uint8_t *disk = state + CONS32_DISK_OFFSET + CONS32_SECTOR_BYTES * reg_read(state, DISK_LBA);
    uint32_t command = reg_read(state, DISK_COMMAND);
    for (uint32_t i = 0; i < CONS32_SECTOR_BYTES; i++) {
        if (command == 1) {
            sector[i] = disk[i];
        } else {
            disk[i] = sector[i];
        }
    }
    reg_write(state, DISK_STATUS, 2);
    irq_raise(state, IRQ_DISK);
}

static void tick_audio(uint8_t *state)
{
    uint32_t divider = reg_read(state, AUDIO_DIVIDER) + 1;
    if (divider != AUDIO_CLOCK_DIVIDER) {
        reg_write(state, AUDIO_DIVIDER, divider);
        return;
    }
    reg_write(state, AUDIO_DIVIDER, 0);

    int32_t mix = 0;
    for (uint32_t voice = 0; voice < VOICE_COUNT; voice++) {
        uint32_t index = VOICES + 3 * voice;
        uint32_t frequency = reg_read(state, index);
        int32_t volume = (int32_t)reg_read(state, index + 1);
        uint32_t phase = (reg_read(state, index + 2) + frequency) % CONS32_SAMPLE_RATE;
        reg_write(state, index + 2, phase);
        if (frequency != 0) {
            mix += phase < CONS32_SAMPLE_RATE / 2 ? volume : -volume;
        }
    }

    uint32_t head = reg_read(state, AUDIO_HEAD);
    uint32_t count = reg_read(state, AUDIO_COUNT);
    uint32_t slot = (head + count) % CONS32_SAMPLE_CAPACITY;
    uint16_t sample = (uint16_t)(mix * 16);
    uint8_t *data = state + REGISTER_OFFSET + 4 * PCM + 2 * slot;
    data[0] = (uint8_t)sample;
    data[1] = (uint8_t)(sample >> 8);
    if (count == CONS32_SAMPLE_CAPACITY) {
        reg_write(state, AUDIO_HEAD, (head + 1) % CONS32_SAMPLE_CAPACITY);
    } else {
        reg_write(state, AUDIO_COUNT, count + 1);
    }
}

uint32_t cons32_audio_read(uint8_t *state, int16_t *samples, uint32_t capacity)
{
    uint32_t count = reg_read(state, AUDIO_COUNT);
    uint32_t length = count < capacity ? count : capacity;
    uint32_t head = reg_read(state, AUDIO_HEAD);
    for (uint32_t i = 0; i < length; i++) {
        uint32_t slot = (head + i) % CONS32_SAMPLE_CAPACITY;
        const uint8_t *data = state + REGISTER_OFFSET + 4 * PCM + 2 * slot;
        int32_t value = data[0] | (int32_t)data[1] << 8;
        samples[i] = (int16_t)(value >= 32768 ? value - 65536 : value);
    }
    reg_write(state, AUDIO_HEAD, (head + length) % CONS32_SAMPLE_CAPACITY);
    reg_write(state, AUDIO_COUNT, count - length);
    return length;
}

void cons32_devices_tick(uint8_t *state)
{
    tick_timers(state);
    tick_disk(state);
    tick_audio(state);
    irq_tick_levels(state);
}
