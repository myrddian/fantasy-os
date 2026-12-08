/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_test.h"

#include <stdlib.h>
#include <string.h>

static void reject_word(uint8_t *state, uint32_t word, uint32_t bad)
{
    uint8_t *field = snapshot_sound_word(state, word);
    uint32_t saved = snapshot_read_word(field);
    snapshot_write_word(field, bad);
    assert(!cons32_devices_valid(state));
    snapshot_write_word(field, saved);
    assert(cons32_devices_valid(state));
}

static void sound_valid_globals_and_output(uint8_t *state)
{
    reject_word(state, 0, 1);           /* Misaligned SRAM address */
    reject_word(state, 0, 0x200000);    /* SRAM address above 2 MiB */
    reject_word(state, 1, 0x10000);     /* Master */
    reject_word(state, 2, 256);         /* STATUS */
    reject_word(state, 3, 2048);        /* Cutoff */
    reject_word(state, 4, 16);          /* Resonance */
    reject_word(state, 5, 8);           /* Filter mode */
    reject_word(state, 6, 16000000);    /* Accumulator */
    reject_word(state, 7, 4096);        /* Ring head */
    reject_word(state, 8, 4097);        /* Ring count */
    reject_word(state, 9, 0x100001);    /* Low above +2^20 */
    reject_word(state, 10, 0xffefffff); /* Band below -2^20 */
    reject_word(state, 11, 1);          /* Reserved */
}

static void sound_valid_channels(uint8_t *state)
{
    const uint32_t channel = 16;
    reject_word(state, channel + 0, 0x200000);
    reject_word(state, channel + 1, 0x200001);
    reject_word(state, channel + 2, 0x200001);
    reject_word(state, channel + 3, 7);
    reject_word(state, channel + 4, 0x200000);
    reject_word(state, channel + 5, 0x200001);
    reject_word(state, channel + 6, 0x200001);
    reject_word(state, channel + 7, 7);
    reject_word(state, channel + 8, 0x80001);
    reject_word(state, channel + 9, 256);
    reject_word(state, channel + 10, 256);
    reject_word(state, channel + 11, 16);
    reject_word(state, channel + 12, 0x200001);
    reject_word(state, channel + 13, 0x10000);
    reject_word(state, channel + 14, 2);
    reject_word(state, channel + 15, 1);

    set_word(state, CHANNEL(0) + CH_LENGTH, 8);
    set_word(state, CHANNEL(0) + CH_LOOP_LENGTH, 8);
    set_word(state, CHANNEL(0) + CH_CONTROL, CH_PLAY | CH_PCM16);
    assert(cons32_devices_valid(state));
    reject_word(state, channel + 0, 1);        /* Playing 16-bit sample at an odd address */
    reject_word(state, channel + 0, 0x1ffffe); /* Playing sample extends beyond SRAM */
    reject_word(state, channel + 2, 1);        /* Loop point at 1 makes the end exceed length */
    reject_word(state, channel + 12, 8);       /* Playing position must precede the end */

    set_word(state, CHANNEL(0) + CH_START, 4);
    assert(cons32_devices_valid(state));
    reject_word(state, channel + 14, 0);        /* Distinct staged fields require a pending flag. */
    reject_word(state, channel + 11, CH_PCM16); /* A stopped channel cannot have pending fields. */
}

static void sound_valid_voices(uint8_t *state)
{
    const uint32_t voice = 144 + 7 * 16;
    reject_word(state, voice + 0, 0x1000000);  /* FREQ */
    reject_word(state, voice + 1, 0x1000);     /* Pulse width */
    reject_word(state, voice + 2, 256);        /* CONTROL */
    reject_word(state, voice + 3, 256);        /* Attack and decay */
    reject_word(state, voice + 4, 256);        /* Sustain and release */
    reject_word(state, voice + 5, 256);        /* VOLUME */
    reject_word(state, voice + 6, 256);        /* PAN */
    reject_word(state, voice + 7, 2);          /* ROUTE */
    reject_word(state, voice + 8, 256);        /* ENV */
    reject_word(state, voice + 9, 256);        /* OSC */
    reject_word(state, voice + 10, 0x1000000); /* Phase */
    reject_word(state, voice + 11, 0x800000);  /* LFSR */
    reject_word(state, voice + 11, 0);         /* Locked LFSR */
    reject_word(state, voice + 12, 4);         /* Unknown envelope stage */
    reject_word(state, voice + 13, 1);         /* A fully released envelope has no counter. */
    reject_word(state, voice + 14, 1);         /* Reserved */
    reject_word(state, voice + 15, 1);

    set_word(state, VOICE(7) + V_ATTACK_DECAY, 0x10);
    set_word(state, VOICE(7) + V_CONTROL, V_GATE);
    tick_frames(state, 0, 1);
    assert(cons32_devices_valid(state));
    reject_word(state, voice + 13, 2); /* Attack period is 2, so count can be only 0 or 1. */
}

void test_sound_validation(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    uint8_t *copy = malloc(CONS32_DEVICE_BYTES);
    assert(copy != NULL);
    memcpy(copy, state, CONS32_DEVICE_BYTES);
    assert(cons32_devices_valid(copy));
    sound_valid_globals_and_output(copy);
    sound_valid_channels(copy);
    sound_valid_voices(copy);
    assert(cons32_devices_valid(state));
    free(copy);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
