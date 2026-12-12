/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_test.h"

#define PAGE UINT32_C(0xf005c000)
#define IRQ_ENABLE_ADDRESS UINT32_C(0xf005a004)
#define LIST_BANK UINT32_C(0xf0264000)
#define DESCRIPTOR_BANK UINT32_C(0xf0260000)
#define READ_REFUSAL(kind) (gfx2_refusal(kind) | UINT32_C(0xffffffff))

static void register_page_reads(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_read(state, PAGE + 0x300) == (CONS32_BUS_READY | 2));
    assert(gfx2_read(state, PAGE + 0x304) == (CONS32_BUS_READY | 1));
    assert(gfx2_read(state, PAGE + 0x308) == CONS32_BUS_READY);
    for (uint32_t offset = 0x310; offset <= 0x334; offset += 4) {
        assert(gfx2_read(state, PAGE + offset) == CONS32_BUS_READY);
    }
    assert(gfx2_read(state, PAGE + 0x360) == (CONS32_BUS_READY | GFX2_MIN_INPUT));
    assert(gfx2_read(state, PAGE + 0x364) == (CONS32_BUS_READY | GFX2_MIN_MAP));
    assert(gfx2_read(state, PAGE + 0x368) == (CONS32_BUS_READY | GFX2_MIN_OUTPUT));
    assert(gfx2_read(state, PAGE + 0x36c) == (CONS32_BUS_READY | GFX2_MIN_VRAM));

    /* Status fields come from the Graphics V2 words: frame, commit, DEFERRED, front indices. */
    gfx2_le_put(gfx2_gfx_word(state, 1), 2);
    gfx2_le_put(gfx2_gfx_word(state, 2), 3);
    gfx2_le_put(gfx2_gfx_word(state, 3), 1);
    gfx2_le_put(gfx2_gfx_word(state, 4), 1);
    gfx2_le_put(gfx2_gfx_word(state, 5), 1);
    assert(gfx2_read(state, PAGE + 0x308) == (CONS32_BUS_READY | 0x3132));
    gfx2_le_put(gfx2_gfx_word(state, 6), 77);
    gfx2_le_put(gfx2_gfx_word(state, 15), 9);
    assert(gfx2_read(state, PAGE + 0x310) == (CONS32_BUS_READY | 77));
    assert(gfx2_read(state, PAGE + 0x334) == (CONS32_BUS_READY | 9));
    free(state);
}

static void register_page_refusals(void)
{
    uint8_t *state = gfx2_machine();
    const uint32_t legacy = CONS32_BUS_PROFILE_LEGACY;
    assert(gfx2_write(state, PAGE + 0x300, 3) == gfx2_refusal(CONS32_REFUSAL_DIRECTION));
    assert(gfx2_bus(state, CONS32_BUS_WRITE, PAGE + 0x300, 3, 15, legacy) == GFX2_ERROR);
    assert(gfx2_write(state, PAGE + 0x360, 0) == gfx2_refusal(CONS32_REFUSAL_DIRECTION));
    assert(gfx2_read(state, PAGE + 0x30c) == READ_REFUSAL(CONS32_REFUSAL_DIRECTION));
    assert(gfx2_bus(state, CONS32_BUS_READ, PAGE + 0x304, 0, 3, CONS32_BUS_PROFILE_V5_1) ==
           (gfx2_refusal(CONS32_REFUSAL_WIDTH) | 0xffff));
    assert(gfx2_bus(state, CONS32_BUS_WRITE, PAGE + 0x304, 0, 1, CONS32_BUS_PROFILE_V5_1) ==
           gfx2_refusal(CONS32_REFUSAL_WIDTH));
    assert(gfx2_write(state, PAGE + 0x304, 4) == gfx2_refusal(CONS32_REFUSAL_VALUE));
    assert(gfx2_write(state, PAGE + 0x30c, 2) == gfx2_refusal(CONS32_REFUSAL_VALUE));
    assert(gfx2_read(state, PAGE + 0x304) == (CONS32_BUS_READY | 1));

    /* COMMIT is refused Busy while a commit is validating. */
    gfx2_le_put(gfx2_gfx_word(state, 2), 1);
    assert(gfx2_write(state, PAGE + 0x30c, 1) == gfx2_refusal(CONS32_REFUSAL_BUSY));
    gfx2_le_put(gfx2_gfx_word(state, 2), 0);

    assert(gfx2_write(state, PAGE + 0x304, 2) == CONS32_BUS_READY);
    assert(gfx2_read(state, PAGE + 0x304) == (CONS32_BUS_READY | 2));
    assert(gfx2_le(gfx2_gfx_word(state, 0)) == 2);

    /* Unmapped offsets of the page. */
    const uint32_t unmapped[] = {0x338, 0x33c, 0x358, 0x35c, 0x370, 0x3fc, 0x302};
    for (uint32_t i = 0; i < sizeof unmapped / sizeof unmapped[0]; i++) {
        assert(gfx2_read(state, PAGE + unmapped[i]) == GFX2_ERROR);
        assert(gfx2_bus(state, CONS32_BUS_READ, PAGE + unmapped[i], 0, 1,
                        CONS32_BUS_PROFILE_V5_1) == GFX2_ERROR);
    }
    gfx2_free(state);
}

static void retired_ranges(void)
{
    uint8_t *state = gfx2_machine();
    const uint32_t addresses[] = {0xf0000000, 0xf004affc, 0xf0100000, 0xf0200000, 0xf024fffc,
                                  0xf0250000, 0xf0265000, 0xf02c0000, 0xf02ffffc};
    for (uint32_t i = 0; i < sizeof addresses / sizeof addresses[0]; i++) {
        assert(gfx2_read(state, addresses[i]) == GFX2_ERROR);
        assert(gfx2_write(state, addresses[i], 1) == GFX2_ERROR);
    }
    /* A retired range answers on its first response edge, with no wait edge. */
    assert(cons32_video_bus(state, CONS32_BUS_READ, 0xf0100000, 0, 15, 0) == GFX2_ERROR);
    assert(cons32_video_bus(state, CONS32_BUS_READ, 0xf02c0000, 0, 15, 0) == GFX2_ERROR);

    /* Retired V1 register offsets. */
    const uint32_t offsets[] = {0x000, 0x004, 0x00c, 0x014, 0x040, 0x094, 0x098,
                                0x0a4, 0x0ac, 0x0b4, 0x0c0, 0x0ec, 0x100, 0x110};
    for (uint32_t i = 0; i < sizeof offsets / sizeof offsets[0]; i++) {
        assert(gfx2_read(state, PAGE + offsets[i]) == GFX2_ERROR);
        assert(gfx2_write(state, PAGE + offsets[i], 1) == GFX2_ERROR);
        assert(gfx2_bus(state, CONS32_BUS_READ, PAGE + offsets[i], 0, 1,
                        CONS32_BUS_PROFILE_V5_1) == GFX2_ERROR);
    }

    /* Kept V1 registers. */
    assert(gfx2_read(state, PAGE + 0x008) == CONS32_BUS_READY);
    assert(gfx2_write(state, PAGE + 0x080, 1) == CONS32_BUS_READY);
    assert(gfx2_read(state, PAGE + 0x080) == (CONS32_BUS_READY | 1));
    assert(gfx2_write(state, PAGE + 0x09c, 3) == CONS32_BUS_READY);
    assert(gfx2_read(state, PAGE + 0x09c) == (CONS32_BUS_READY | 3));
    assert(gfx2_le(gfx2_extension_word(state, 1)) == 3);
    assert(gfx2_read(state, PAGE + 0x0b0) == READ_REFUSAL(CONS32_REFUSAL_DIRECTION));
    assert(gfx2_bus(state, CONS32_BUS_READ, PAGE + 0x080, 0, 1, CONS32_BUS_PROFILE_V5_1) ==
           (gfx2_refusal(CONS32_REFUSAL_WIDTH) | 0xff));

    /* GRAPHICS_RELEASE clears the Display Copper selection and sets STOP. */
    assert(gfx2_write(state, PAGE + 0x304, 2) == CONS32_BUS_READY);
    assert(gfx2_write(state, PAGE + 0x0b0, 2) == gfx2_refusal(CONS32_REFUSAL_VALUE));
    assert(gfx2_write(state, PAGE + 0x0b0, 1) == CONS32_BUS_READY);
    assert(gfx2_read(state, PAGE + 0x09c) == CONS32_BUS_READY);
    assert(gfx2_read(state, PAGE + 0x304) == (CONS32_BUS_READY | 1));
    gfx2_free(state);
}

static void working_banks(void)
{
    uint8_t *state = gfx2_machine();
    const uint32_t list[] = {LIST_BANK, LIST_BANK + 0xffc};
    const uint32_t descriptor[] = {DESCRIPTOR_BANK, DESCRIPTOR_BANK + 0x3ffc};
    uint8_t *set = state + CONS32_V2_BANK_SETS_OFFSET;
    for (uint32_t i = 0; i < 2; i++) {
        uint32_t addresses[2] = {list[i], descriptor[i]};
        uint32_t offsets[2] = {list[i] - LIST_BANK,
                               CONS32_V2_LIST_BYTES + descriptor[i] - DESCRIPTOR_BANK};
        for (uint32_t bank = 0; bank < 2; bank++) {
            uint32_t address = addresses[bank];
            assert(cons32_video_bus(state, CONS32_BUS_WRITE, address, 0xab00, 2, 0) == 0);
            assert(cons32_video_bus(state, CONS32_BUS_WRITE, address, 0xab00, 2, 1) ==
                   CONS32_BUS_READY);
            assert(cons32_video_bus(state, CONS32_BUS_WRITE, address, 0xcd000000, 8, 1) ==
                   CONS32_BUS_READY);
            assert(cons32_video_bus(state, CONS32_BUS_READ, address, 0, 15, 0) == 0);
            assert(cons32_video_bus(state, CONS32_BUS_READ, address, 0, 15, 1) ==
                   (CONS32_BUS_READY | 0xcd00ab00));
            assert(gfx2_le(set + offsets[bank]) == 0xcd00ab00);
        }
    }
    /* The pending and active sets are out of the CPU's reach. */
    for (uint32_t byte = CONS32_V2_SET_BYTES; byte < 3 * CONS32_V2_SET_BYTES; byte++) {
        assert(set[byte] == 0);
    }
    gfx2_free(state);
}

static void kept_window_regions(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, 0xf0252000, 0x00112233) == CONS32_BUS_READY);
    assert(gfx2_le(state + CONS32_V2_SCENE_PALETTE_OFFSET) == 0x00112233);
    assert(gfx2_write(state, 0xf0254000, 0x44) == CONS32_BUS_READY);
    assert(gfx2_le(state + CONS32_V2_COPPER_BANK_OFFSET) == 0x44);
    assert(gfx2_write(state, 0xf0258004, 0x55) == CONS32_BUS_READY);
    assert(gfx2_le(state + CONS32_V2_COPPER_BANK_OFFSET + 2 * 8192 + 4) == 0x55);
    assert(gfx2_write(state, CONS32_GLYPH_MAP_BASE + 8, 0x66) == CONS32_BUS_READY);
    assert(gfx2_le(state + CONS32_V2_GLYPH_MAP_OFFSET + 8) == 0x66);
    assert(gfx2_write(state, CONS32_GLYPH_RAM_BASE + 12, 0x77) == CONS32_BUS_READY);
    assert(gfx2_le(state + CONS32_V2_GLYPH_RAM_OFFSET + 12) == 0x77);
    assert(gfx2_read(state, 0xf0252400) == GFX2_ERROR);
    assert(gfx2_read(state, 0xf025c000) == GFX2_ERROR);

    /* The effective Display Copper bank is locked, as in v8. */
    gfx2_le_put(gfx2_extension_word(state, 3), 1);
    assert(gfx2_write(state, 0xf0258000, 0) == gfx2_refusal(CONS32_REFUSAL_LOCKED));
    assert(gfx2_write(state, 0xf025a000, 0) == CONS32_BUS_READY);
    free(state);
}

static void irq_width(void)
{
    uint8_t *state = gfx2_machine();
    /* Eleven bits: bit 11 and above are not kept. */
    assert(gfx2_write(state, IRQ_ENABLE_ADDRESS, 0xfff) == CONS32_BUS_READY);
    assert(gfx2_read(state, IRQ_ENABLE_ADDRESS) == (CONS32_BUS_READY | 0x7ff));
    assert(cons32_devices_seq_irq_access(state, CONS32_BUS_READ, IRQ_ENABLE_ADDRESS, 0, 15,
                                         CONS32_BUS_PROFILE_V5_1) == (CONS32_BUS_READY | 0x7ff));
    assert(cons32_devices_seq_irq_access(state, CONS32_BUS_WRITE, IRQ_ENABLE_ADDRESS, 0x400, 15,
                                         CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
    assert(gfx2_read(state, IRQ_ENABLE_ADDRESS) == (CONS32_BUS_READY | 0x400));
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);

    /* A V1 machine keeps its masks: the CPU's 8 bits and the sequencer's 9. Bits 9 and 10 are
     * dropped from the CPU's view and bit 10 from the sequencer's. */
    uint8_t *v1 = calloc(CONS32_DEVICE_BYTES, 1);
    assert(v1 != NULL);
    cons32_devices_reset(v1, CONS32_RAM_BYTES);
    assert(gfx2_write(v1, IRQ_ENABLE_ADDRESS, 0x7ff) == CONS32_BUS_READY);
    assert(gfx2_read(v1, IRQ_ENABLE_ADDRESS) == (CONS32_BUS_READY | 0xff));
    assert(cons32_devices_seq_irq_access(v1, CONS32_BUS_WRITE, IRQ_ENABLE_ADDRESS, 0x7ff, 15,
                                         CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
    assert(cons32_devices_seq_irq_access(v1, CONS32_BUS_READ, IRQ_ENABLE_ADDRESS, 0, 15,
                                         CONS32_BUS_PROFILE_V5_1) == (CONS32_BUS_READY | 0x1ff));
    free(v1);
}

void test_gfx2_bus(void)
{
    register_page_reads();
    register_page_refusals();
    retired_ranges();
    working_banks();
    kept_window_regions();
    irq_width();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
