/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#define ZERO_COST UINT32_C(4161)
#define RESULT(code, index) ((uint32_t)(code) | (uint32_t)(index) << 16)

enum { ENCODING = 1, TARGET, NESTING, CAP, DESCRIPTOR, BOUNDS };

/* A fresh machine with a list written from index 0, committed. Returns COMMIT_RESULT. */
static uint32_t commit_list(uint8_t *state, const uint32_t *list, uint32_t words)
{
    for (uint32_t i = 0; i < words; i++) {
        gfx2_put_list(state, i, list[i]);
    }
    return gfx2_commit(state);
}

static uint32_t list_result(const uint32_t *list, uint32_t words)
{
    uint8_t *state = gfx2_machine();
    uint32_t result = commit_list(state, list, words);
    uint32_t refusals = gfx2_reg(state, 0x330);
    assert(gfx2_commit_state(state) == (result == 0 ? 2u : 3u));
    assert(refusals == (result == 0 ? 0u : 1u));
    gfx2_free(state);
    return result;
}

static uint32_t list_cost(const uint32_t *list, uint32_t words)
{
    uint8_t *state = gfx2_machine();
    assert(commit_list(state, list, words) == 0);
    uint32_t cost = gfx2_reg(state, 0x318);
    gfx2_free(state);
    return cost;
}

static void zero_commit(void)
{
    uint8_t *state = gfx2_machine();
    const uint8_t *pending = state + CONS32_V2_BANK_SETS_OFFSET + CONS32_V2_SET_BYTES;
    gfx2_put_list(state, 0, 0x01000002);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    assert(gfx2_reg(state, 0x310) == 1);
    assert(gfx2_commit_state(state) == 1);
    assert(gfx2_le(pending) == 0x01000002);

    /* The pending set is frozen at the COMMIT: later working writes do not reach it. */
    cons32_devices_tick(state);
    assert(gfx2_le(gfx2_gfx_word(state, 16)) == GFX2_COPY_EDGES);
    gfx2_put_list(state, 0, 0xff000000);
    gfx2_put_list(state, 2, 0xff000000);
    gfx2_ticks(state, GFX2_COPY_EDGES - 1);
    assert(gfx2_commit_state(state) == 1);
    assert(gfx2_le(gfx2_gfx_word(state, 16)) == 1);
    assert(gfx2_reg(state, 0x314) == 0 && gfx2_reg(state, 0x318) == 0);
    cons32_devices_tick(state);
    assert(gfx2_le(gfx2_gfx_word(state, 16)) == 0);
    assert(gfx2_commit_state(state) == 2);
    assert(gfx2_reg(state, 0x314) == 0 && gfx2_reg(state, 0x318) == ZERO_COST + 1);
    assert(gfx2_le(pending) == 0x01000002);
    assert(cons32_devices_valid(state) == 1);

    /* The zero list costs 64 + 1 + 4,096 and is PENDING exactly 5,120 edges after COMMIT. */
    gfx2_put_list(state, 0, 0);
    gfx2_put_list(state, 2, 0);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, GFX2_COPY_EDGES);
    assert(gfx2_commit_state(state) == 1);
    cons32_devices_tick(state);
    assert(gfx2_commit_state(state) == 2);
    assert(gfx2_reg(state, 0x310) == 2 && gfx2_reg(state, 0x314) == 0);
    assert(gfx2_reg(state, 0x318) == ZERO_COST);

    /* A refused commit keeps COMMIT_COST and discards its pending set. */
    gfx2_put_list(state, 0, 0x01000001);
    gfx2_put_list(state, 1, 0x20000000);
    assert(gfx2_commit(state) == RESULT(ENCODING, 1));
    assert(gfx2_commit_state(state) == 3 && gfx2_reg(state, 0x330) == 1);
    assert(gfx2_reg(state, 0x318) == ZERO_COST && gfx2_le(pending) == 0);
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

static void commit_busy(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    cons32_devices_tick(state);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == gfx2_refusal(CONS32_REFUSAL_BUSY));
    gfx2_ticks(state, GFX2_COPY_EDGES - 1);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == gfx2_refusal(CONS32_REFUSAL_BUSY));
    assert(gfx2_reg(state, 0x310) == 1);
    cons32_devices_tick(state);

    /* A COMMIT while PENDING is accepted and replaces the pending set. */
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    assert(gfx2_reg(state, 0x310) == 2 && gfx2_commit_state(state) == 1);
    gfx2_free(state);
}

static uint64_t bank_read(uint8_t *state, uint32_t address, uint32_t waited)
{
    return cons32_video_bus(state, CONS32_BUS_READ, address, 0, 15, waited);
}

static void window_wait(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_list(state, 1, 0x1234);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    cons32_devices_tick(state);

    /* First presented inside the window: two wait edges, for either working bank. */
    const uint32_t banks[] = {GFX2_LIST_BANK + 4, GFX2_DESCRIPTOR_BANK + 0x3ffc};
    for (uint32_t i = 0; i < 2; i++) {
        assert(bank_read(state, banks[i], 0) == 0);
        assert(gfx2_le(gfx2_gfx_word(state, 18)) == 1);
        assert(bank_read(state, banks[i], 1) == 0);
        uint64_t reply = bank_read(state, banks[i], 2);
        assert(reply == (CONS32_BUS_READY | (i == 0 ? 0x1234u : 0u)));
        assert(gfx2_le(gfx2_gfx_word(state, 18)) == 0);
    }
    /* Other window memories keep one wait edge. */
    assert(bank_read(state, 0xf0252000, 0) == 0);
    assert(bank_read(state, 0xf0252000, 1) == CONS32_BUS_READY);

    /* The decision holds when the window ends during the access. */
    gfx2_ticks(state, GFX2_COPY_EDGES - 1);
    assert(gfx2_le(gfx2_gfx_word(state, 16)) == 1);
    assert(bank_read(state, banks[0], 0) == 0);
    cons32_devices_tick(state);
    assert(gfx2_commit_state(state) == 2);
    assert(bank_read(state, banks[0], 1) == 0);
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, banks[0], 7, 15, 2) == CONS32_BUS_READY);
    assert(gfx2_le(gfx2_gfx_word(state, 18)) == 0);

    /* After the window one wait edge again. */
    assert(bank_read(state, banks[0], 0) == 0);
    assert(bank_read(state, banks[0], 1) == (CONS32_BUS_READY | 7));
    gfx2_free(state);
}

static void flow_refusals(void)
{
    const uint32_t backward[] = {0x01000002, 0, 0x01000001};
    assert(list_result(backward, 3) == RESULT(TARGET, 2));
    const uint32_t self[] = {0x01000000};
    assert(list_result(self, 1) == RESULT(TARGET, 0));
    const uint32_t past[] = {0x01000400};
    assert(list_result(past, 1) == RESULT(TARGET, 0));
    const uint32_t nested[] = {0x040000ff, 0x040000ff, 0x05000000, 0x05000000, 0};
    assert(list_result(nested, 5) == RESULT(CAP, 2));
    const uint32_t end_in_loop[] = {0x04000002, 0};
    assert(list_result(end_in_loop, 2) == RESULT(NESTING, 1));
    const uint32_t third_loop[] = {0x04000002, 0x04000002, 0x04000002};
    assert(list_result(third_loop, 3) == RESULT(NESTING, 2));
    const uint32_t lone_endl[] = {0x05000000};
    assert(list_result(lone_endl, 1) == RESULT(NESTING, 0));
    const uint32_t lone_ret[] = {0x03000000};
    assert(list_result(lone_ret, 1) == RESULT(NESTING, 0));
    const uint32_t deep[] = {0x02000001, 0x02000002, 0x02000003, 0x02000004, 0x02000005};
    assert(list_result(deep, 5) == RESULT(NESTING, 4));
    /* RET needs the loop depth its CALL had. */
    const uint32_t ret_in_loop[] = {0x02000002, 0, 0x04000002, 0x03000000};
    assert(list_result(ret_in_loop, 4) == RESULT(NESTING, 3));

    const uint32_t encodings[][2] = {
        {0x16000000, 0}, {0xff000000, 0}, {0x00000001, 0}, {0x00010000, 0},
        {0x04000000, 0}, {0x04000100, 0}, {0x03000001, 0}, {0x06002000, 0},
    };
    for (uint32_t i = 0; i < sizeof encodings / sizeof encodings[0]; i++) {
        assert(list_result(encodings[i], 2) == RESULT(ENCODING, 0));
    }
}

static void flow_costs(void)
{
    /* CALL 2 + RET 2 + END 1, LOOP 1 + ENDL 1 three times + END 1. */
    const uint32_t call[] = {0x02000002, 0, 0x03000000};
    assert(list_cost(call, 3) == 64 + 4096 + 5);
    const uint32_t loop[] = {0x04000003, 0x05000000, 0};
    assert(list_cost(loop, 3) == 64 + 4096 + 1 + 3 + 1);
    const uint32_t jump[] = {0x01000002, 0xff000000, 0};
    assert(list_cost(jump, 3) == 64 + 4096 + 2);
    /* A loop inside a routine closes before the RET. */
    const uint32_t routine[] = {0x02000002, 0, 0x04000002, 0x05000000, 0x03000000};
    assert(list_cost(routine, 5) == 64 + 4096 + 2 + 1 + 1 + 1 + 2 + 1);
}

static void skipz(void)
{
    /* SKIPZ slot 32 bit 0, then JUMP 3, an invalid word and END. */
    const uint32_t list[] = {0x06000020, 0x01000003, 0xff000000, 0};
    uint8_t *state = gfx2_machine();
    assert(commit_list(state, list, 4) == RESULT(ENCODING, 2));
    gfx2_put_slot(state, 32, 3, 1);
    assert(gfx2_commit(state) == 0);
    assert(gfx2_reg(state, 0x318) == 64 + 4096 + 2 + 1 + 1);
    /* Bit 4 of word 3 of slot 255 is clear: the skipped END costs nothing. */
    gfx2_put_list(state, 0, 0x060004ff);
    gfx2_put_list(state, 1, 0);
    gfx2_put_list(state, 2, 0);
    assert(gfx2_commit(state) == 0);
    assert(gfx2_reg(state, 0x318) == 64 + 4096 + 2 + 1);
    gfx2_free(state);

    const uint32_t surface_slot[] = {0x0600001f, 0};
    assert(list_result(surface_slot, 2) == RESULT(DESCRIPTOR, 0));
    const uint32_t forbidden[][2] = {{0x06000020, 0x04000001}, {0x06000020, 0x05000000},
                                     {0x06000020, 0x03000000}};
    for (uint32_t i = 0; i < 3; i++) {
        assert(list_result(forbidden[i], 2) == RESULT(NESTING, 0));
    }
    /* A skipped command is checked for its opcode and LEN only (stage 3 ruling T11). */
    const uint32_t skipped[][3] = {{0x06000020, 0x00010000, 0}, {0x06000020, 0x20000000, 0},
                                   {0x06000020, 0x00000005, 0}};
    assert(list_result(skipped[0], 3) == RESULT(ENCODING, 1));
    assert(list_result(skipped[1], 3) == RESULT(ENCODING, 1));
    assert(list_result(skipped[2], 3) == 0);
}

static void list_end(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_list(state, 0, 0x010003ff);
    gfx2_put_list(state, 1023, 0x06000020);
    assert(gfx2_commit(state) == RESULT(TARGET, 1023));
    gfx2_put_list(state, 1023, 0x01000000 | 1023);
    assert(gfx2_commit(state) == RESULT(TARGET, 1023));
    gfx2_put_list(state, 1023, 0);
    assert(gfx2_commit(state) == 0);
    gfx2_free(state);
}

/* A machine whose frame descriptor has the given words 0 to 5. Returns COMMIT_RESULT. */
static uint32_t frame_result(const uint32_t words[6], uint32_t extra_word, uint32_t extra)
{
    uint8_t *state = gfx2_machine();
    for (uint32_t word = 0; word < 6; word++) {
        gfx2_put_slot(state, 0, word, words[word]);
    }
    gfx2_put_slot(state, 0, extra_word, extra);
    gfx2_put_list(state, 0, 0xff000000);
    gfx2_put_list(state, 1, 0);
    uint32_t encoding = gfx2_commit(state);
    gfx2_put_list(state, 0, 0);
    uint32_t result = gfx2_commit(state);
    assert(encoding == (result == 0 ? RESULT(ENCODING, 0) : result));
    gfx2_free(state);
    return result;
}

static void frame_descriptor(void)
{
    const uint32_t vram = GFX2_MIN_VRAM;
    const uint32_t good[6] = {0, 0xc0000, 0x180000, 0x1cb000, 0x01e00280, 0x33};
    assert(frame_result(good, 5, 0x33) == 0);
    /* A flip bit without its valid bit is checked first and reports index 0. */
    assert(frame_result(good, 5, 0x10) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 5, 0x22) == 0);
    assert(frame_result(good, 5, 0x21) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 5, 0x37) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 6, 1) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 15, 1) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 1, 0xc0002) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 4, 0) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 4, 0x01e00281) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 4, 0x01e10280) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 4, 0x02e00280) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(good, 4, 0x00010001) == 0);
    assert(frame_result(good, 1, 0xa0000) == RESULT(BOUNDS, 0));
    assert(frame_result(good, 3, 0x0bf000) == RESULT(BOUNDS, 0));
    assert(frame_result(good, 3, vram - 307200) == 0);
    assert(frame_result(good, 3, vram - 307196) == RESULT(BOUNDS, 0));
    assert(frame_result(good, 3, 0xfffffffc) == RESULT(BOUNDS, 0));

    /* An invalid pair is not checked against the others, and needs no scene size. */
    const uint32_t raster_only[6] = {0, 0xc0000, 0, 0, 0, 0x11};
    assert(frame_result(raster_only, 5, 0x11) == 0);
    assert(frame_result(raster_only, 5, 0x01) == 0);
    assert(frame_result(raster_only, 1, 0xa0000) == RESULT(BOUNDS, 0));
    /* Page words are still addresses inside VRAM. */
    assert(frame_result(raster_only, 2, 2) == RESULT(DESCRIPTOR, 0));
    assert(frame_result(raster_only, 2, vram) == RESULT(BOUNDS, 0));
}

void test_gfx2_validate(void)
{
    zero_commit();
    commit_busy();
    window_wait();
    flow_refusals();
    flow_costs();
    skipz();
    list_end();
    frame_descriptor();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
