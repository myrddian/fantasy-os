/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_test.h"
#include "list_engine.h"

#define CONTROL UINT32_C(0xf005e000)
#define CHANNEL UINT32_C(0xf005e100)
#define IRQ UINT32_C(0xf005a000)
#define LIST UINT32_C(0x1000)
#define DESC UINT32_C(0x1100)
#define DATA UINT32_C(0x2000)
#define SCRATCH UINT32_C(0xf0260040)
#define FAIL (CONS32_BUS_READY | CONS32_BUS_ERROR)
#define REFUSED (CONS32_BUS_READY | CONS32_BUS_REFUSED)

static uint64_t mmio(ListEngine *engine, uint32_t command, uint32_t address, uint32_t value,
                     uint32_t lanes, uint32_t profile)
{
    const ListDeviceView view = {.ram_bytes = 0x1000000};
    return list_control_access(engine, NULL, &view, command, address, value, lanes, profile);
}

static void write_reg(ListEngine *engine, uint32_t address, uint32_t value)
{
    assert(mmio(engine, CONS32_BUS_WRITE, address, value, 15, CONS32_BUS_PROFILE_V5_1) ==
           CONS32_BUS_READY);
}

static uint32_t read_reg(ListEngine *engine, uint32_t address)
{
    uint64_t reply = mmio(engine, CONS32_BUS_READ, address, 0, 15, CONS32_BUS_PROFILE_V5_1);
    assert(reply >> 32 == 1);
    return (uint32_t)reply;
}

static void start(ListEngine *engine, uint32_t pairs, uint32_t authority)
{
    write_reg(engine, CHANNEL, LIST);
    write_reg(engine, CHANNEL + 4, pairs);
    write_reg(engine, CHANNEL + 0x18, authority);
    write_reg(engine, CHANNEL + 0x24, 1);
    assert(read_reg(engine, CHANNEL + 0x28) == 1);
}

static void complete(ListEngine *engine, uint32_t command, uint32_t address, uint32_t data,
                     uint64_t reply)
{
    ListRequest request;
    assert(list_request(engine, 0, &request));
    assert(request.channel == 0 && request.command == command && request.address == address &&
           request.data == data && request.lanes == 15);
    list_complete(engine, &request, reply);
}

static uint32_t pair(ListEngine *engine, uint32_t count, uint32_t first, uint32_t second)
{
    uint32_t address = LIST + 8 * count;
    complete(engine, CONS32_BUS_READ, address, 0, CONS32_BUS_READY | first);
    complete(engine, CONS32_BUS_READ, address + 4, 0, CONS32_BUS_READY | second);
    return list_step(engine);
}

static void descriptor(ListEngine *engine, const uint32_t *words)
{
    for (uint32_t i = 0; i < 4; i++) {
        complete(engine, CONS32_BUS_READ, DESC + 4 * i, 0, CONS32_BUS_READY | words[i]);
    }
}

static void configure_transfer(ListEngine *engine, uint32_t bytes)
{
    write_reg(engine, CHANNEL + 0x08, DESC);
    write_reg(engine, CHANNEL + 0x0c, 1);
    write_reg(engine, CHANNEL + 0x10, DATA);
    write_reg(engine, CHANNEL + 0x14, bytes);
}

static void test_list_control(void)
{
    ListEngine engine = {0};
    assert(read_reg(&engine, CONTROL) == 1);
    uint64_t reply = mmio(&engine, CONS32_BUS_READ, CHANNEL, 0, 3, CONS32_BUS_PROFILE_V5_1);
    assert(reply == (REFUSED | UINT64_C(0x20000000000) | UINT64_C(0xffff)));
    assert(mmio(&engine, CONS32_BUS_READ, CHANNEL, 0, 3, CONS32_BUS_PROFILE_LEGACY) == FAIL);
    assert(read_reg(&engine, CHANNEL + 0x50) == 0);
    assert(mmio(&engine, CONS32_BUS_READ, CHANNEL + 0x54, 0, 15, CONS32_BUS_PROFILE_V5_1) == FAIL);
    assert(mmio(&engine, CONS32_BUS_READ, CHANNEL + 1, 0, 15, CONS32_BUS_PROFILE_V5_1) == FAIL);
    assert(mmio(&engine, CONS32_BUS_WRITE, CONTROL + 0x800, 5, 15, CONS32_BUS_PROFILE_V5_1) ==
           (REFUSED | UINT64_C(0x10000000000)));

    write_reg(&engine, CHANNEL, UINT32_C(0xfffffff8));
    write_reg(&engine, CHANNEL + 4, 2);
    reply = mmio(&engine, CONS32_BUS_WRITE, CHANNEL + 0x24, 1, 15, CONS32_BUS_PROFILE_V5_1);
    assert(reply == (REFUSED | UINT64_C(0x30000000000)));
    assert(read_reg(&engine, CHANNEL + 0x2c) == 0);
    write_reg(&engine, CHANNEL + 8, LIST + 4);
    write_reg(&engine, CHANNEL + 0x0c, 1);
    write_reg(&engine, CHANNEL, LIST);
    reply = mmio(&engine, CONS32_BUS_WRITE, CHANNEL + 0x24, 1, 15, CONS32_BUS_PROFILE_V5_1);
    assert(reply == (REFUSED | UINT64_C(0x30000000000)));
    assert(!list_active(&engine));
}

static void test_list_flow_and_irq(void)
{
    ListEngine engine = {0};
    ListDeviceView view = {.clocks = 20};
    start(&engine, 5, 0);
    assert(pair(&engine, 0, 0x50000004, 0) == 0);
    assert(read_reg(&engine, CHANNEL + 0x30) == 16);
    write_reg(&engine, CHANNEL + 0x34, 16);
    assert(pair(&engine, 1, 0x60000002, 0) == 0);
    assert(pair(&engine, 0, 0x50000004, 0) == 0);
    assert(pair(&engine, 1, 0x60000002, 0) == 0);
    assert(pair(&engine, 2, 0x20000000, 21) == 0);
    assert(pair(&engine, 3, 0x50000007, 0) == 1);
    assert(read_reg(&engine, CHANNEL + 0x28) == 4);
    list_events(&engine, &view, &view, 1);
    assert(read_reg(&engine, CHANNEL + 0x30) == 16);
    view.clocks++;
    list_events(&engine, &view, &view, 0);
    assert(read_reg(&engine, CHANNEL + 0x30) == (16 | 128));
    assert(pair(&engine, 4, 0, 0) == 0);
    assert(read_reg(&engine, CHANNEL + 0x28) == 9);
    assert(read_reg(&engine, CONTROL + 8) == 1);
    assert(!list_active(&engine));

    uint8_t *devices = calloc(1, CONS32_DEVICE_BYTES);
    assert(devices != NULL);
    assert(cons32_devices_bus(devices, CONS32_BUS_WRITE, IRQ + 4, 0x100, 15) == CONS32_BUS_READY);
    assert(!cons32_devices_irq(devices));
    assert(cons32_devices_seq_irq_access(devices, CONS32_BUS_WRITE, IRQ + 4, 0x100, 15,
                                         CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
    assert(list_irq_pending(&engine));
    cons32_devices_seq_irq(devices);
    assert(cons32_devices_irq(devices));
    assert(cons32_devices_bus(devices, CONS32_BUS_READ, IRQ, 0, 15) == CONS32_BUS_READY);
    assert(cons32_devices_seq_irq_access(devices, CONS32_BUS_WRITE, IRQ + 8, 0x100, 15,
                                         CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
    assert(!cons32_devices_irq(devices));
    cons32_devices_seq_irq(devices);
    assert(cons32_devices_irq(devices));
    write_reg(&engine, CHANNEL + 0x34, UINT32_MAX);
    assert(!list_irq_pending(&engine));
    assert(cons32_devices_irq(devices));
    free(devices);
}

static void test_list_copy_and_cancel(void)
{
    ListEngine engine = {0};
    configure_transfer(&engine, 8);
    write_reg(&engine, CHANNEL + 0x1c, SCRATCH);
    write_reg(&engine, CHANNEL + 0x20, 8);
    start(&engine, 2, 2);
    assert(pair(&engine, 0, 0x30000000, 0) == 0);
    const uint32_t words[] = {DATA, SCRATCH, 2, 0};
    descriptor(&engine, words);
    complete(&engine, CONS32_BUS_READ, DATA, 0, CONS32_BUS_READY | UINT32_C(0xa22b13c4));
    complete(&engine, CONS32_BUS_WRITE, SCRATCH, UINT32_C(0xa22b13c4), CONS32_BUS_READY);
    complete(&engine, CONS32_BUS_READ, DATA + 4, 0, CONS32_BUS_READY | 42);
    complete(&engine, CONS32_BUS_WRITE, SCRATCH + 4, 42, REFUSED);
    assert(read_reg(&engine, CHANNEL + 0x3c) == 1);
    assert(read_reg(&engine, CHANNEL + 0x28) == 0x30b);
    assert(read_reg(&engine, CHANNEL + 0x40) == SCRATCH + 4);

    write_reg(&engine, CHANNEL + 0x24, 1);
    assert(pair(&engine, 0, 0x30000000, 0) == 0);
    descriptor(&engine, words);
    complete(&engine, CONS32_BUS_READ, DATA, 0, CONS32_BUS_READY | 17);
    ListRequest old_request;
    assert(list_request(&engine, 0, &old_request));
    write_reg(&engine, CHANNEL + 0x24, 2);
    assert(read_reg(&engine, CHANNEL + 0x28) == 10);
    write_reg(&engine, CHANNEL + 0x24, 1);
    list_complete(&engine, &old_request, CONS32_BUS_READY);
    assert(read_reg(&engine, CHANNEL + 0x2c) == 3);
    assert(read_reg(&engine, CHANNEL + 0x3c) == 0);
    assert(read_reg(&engine, CHANNEL + 0x30) == 0);
}

static void test_list_ranges_and_stream(void)
{
    ListEngine engine = {0};
    configure_transfer(&engine, 256);
    start(&engine, 2, 2);
    assert(pair(&engine, 0, 0x30000000, 0) == 0);
    const uint32_t forbidden[] = {DATA, UINT32_C(0xf0054000), 1, 0};
    descriptor(&engine, forbidden);
    assert(read_reg(&engine, CHANNEL + 0x28) == 0x20b);
    assert(read_reg(&engine, CHANNEL + 0x3c) == 0);

    write_reg(&engine, CHANNEL + 0x18, 2);
    write_reg(&engine, CHANNEL + 0x24, 1);
    assert(pair(&engine, 0, 0x1005a008, 1) == 0);
    assert(read_reg(&engine, CHANNEL + 0x28) == 0x20b);

    write_reg(&engine, CHANNEL + 0x18, 1);
    write_reg(&engine, CHANNEL + 0x24, 1);
    assert(pair(&engine, 0, 0x40000000, 0) == 0);
    const uint32_t stream[] = {DATA, 64, 3, 0};
    descriptor(&engine, stream);
    assert(read_reg(&engine, CHANNEL + 0x28) == 5);
    assert(read_reg(&engine, CHANNEL + 0x4c) == 64);
    assert(read_reg(&engine, CHANNEL + 0x30) == (1u << 19));
    assert(mmio(&engine, CONS32_BUS_WRITE, CHANNEL + 0x48, 4, 15, CONS32_BUS_PROFILE_V5_1) ==
           (REFUSED | UINT64_C(0x30000000000)));
    write_reg(&engine, CHANNEL + 0x48, 3);
    assert(read_reg(&engine, CHANNEL + 0x48) == 3);
    write_reg(&engine, CHANNEL + 0x24, 2);
    assert(read_reg(&engine, CHANNEL + 0x4c) == 0);
    assert(read_reg(&engine, CHANNEL + 0x28) == 10);
}

static void test_list_reverse_copy(void)
{
    ListEngine engine = {0};
    configure_transfer(&engine, 4);
    write_reg(&engine, CHANNEL + 0x1c, SCRATCH);
    write_reg(&engine, CHANNEL + 0x20, 4);
    start(&engine, 2, 2);
    const uint32_t other = CHANNEL + 0x80;
    write_reg(&engine, other, DATA);
    write_reg(&engine, other + 4, 1);
    assert(mmio(&engine, CONS32_BUS_WRITE, other + 0x24, 1, 15, CONS32_BUS_PROFILE_V5_1) ==
           (REFUSED | UINT64_C(0x40000000000)));
    assert(pair(&engine, 0, 0x30000000, 0) == 0);
    const uint32_t words[] = {DATA, SCRATCH, 1, 1};
    descriptor(&engine, words);
    complete(&engine, CONS32_BUS_READ, SCRATCH, 0, CONS32_BUS_READY | UINT32_C(0x44332211));
    complete(&engine, CONS32_BUS_WRITE, DATA, UINT32_C(0x44332211), CONS32_BUS_READY);
    assert(read_reg(&engine, CHANNEL + 0x3c) == 1);
    assert(pair(&engine, 1, 0, 0) == 0);
    assert(read_reg(&engine, CHANNEL + 0x28) == 9);
}

static void test_list_sound_authority(void)
{
    ListEngine engine = {0};
    const uint32_t other = CHANNEL + 0x80;
    start(&engine, 2, 0x101);
    write_reg(&engine, other, LIST + 16);
    write_reg(&engine, other + 4, 1);
    write_reg(&engine, other + 0x18, 0x101);
    assert(mmio(&engine, CONS32_BUS_WRITE, other + 0x24, 1, 15, CONS32_BUS_PROFILE_V5_1) ==
           (REFUSED | UINT64_C(0x40000000000)));
    assert(read_reg(&engine, other + 0x2c) == 0);

    write_reg(&engine, other + 0x18, 0x201);
    write_reg(&engine, other + 0x24, 1);
    assert(pair(&engine, 0, 0x1005b400, 0x123456) == 0);
    complete(&engine, CONS32_BUS_WRITE, UINT32_C(0xf005b400), 0x123456, CONS32_BUS_READY);
    assert(pair(&engine, 1, 0x1005b440, 1) == 0);
    assert(read_reg(&engine, CHANNEL + 0x28) == 0x20b);
    assert(read_reg(&engine, other + 0x28) == 1);
}

static void test_list_wait_wrap(void)
{
    ListEngine engine = {0};
    ListDeviceView view = {.clocks = UINT32_MAX};
    start(&engine, 3, 0);
    assert(pair(&engine, 0, 0x20000000, 1) == 0);
    assert(pair(&engine, 1, 0x50000000, 0) == 1);
    list_events(&engine, &view, &view, 1);
    view.clocks++;
    list_events(&engine, &view, &view, 0);
    assert(read_reg(&engine, CHANNEL + 0x30) == 0);
    view.clocks++;
    list_events(&engine, &view, &view, 0);
    assert(read_reg(&engine, CHANNEL + 0x30) == 1);
    assert(pair(&engine, 2, 0, 0) == 0);
}

static void wait_signal(ListEngine *engine, uint32_t mode, uint32_t count)
{
    start(engine, 3, 0);
    assert(pair(engine, 0, 0x20000000 | mode, count) == 0);
    assert(pair(engine, 1, 0x50000004, 0) == 1);
}

static void test_list_absolute_arm_edge(void)
{
    ListEngine engine = {0};
    const ListDeviceView before = {.clocks = UINT32_MAX, .sample = 26};
    const ListDeviceView after = {.clocks = UINT64_C(1) << 32, .sample = 27};
    wait_signal(&engine, 0, 0);
    list_events(&engine, &before, &after, 1);
    assert(read_reg(&engine, CHANNEL + 0x30) == 16);
    engine = (ListEngine){0};
    wait_signal(&engine, 1, 27);
    list_events(&engine, &before, &after, 1);
    assert(read_reg(&engine, CHANNEL + 0x30) == 16);

    for (uint32_t mode = 0; mode < 2; mode++) {
        engine = (ListEngine){0};
        uint32_t reached = mode == 0 ? (uint32_t)before.clocks : before.sample;
        wait_signal(&engine, mode, reached);
        list_events(&engine, &before, &after, 1);
        assert(read_reg(&engine, CHANNEL + 0x28) == 0x40b);
        assert(read_reg(&engine, CHANNEL + 0x30) == (1u << 17));
    }
}

static void test_list_device_arm_edge(void)
{
    ListEngine engine = {0};
    const ListDeviceView busy = {.pcm_bound = true, .fifo_words = 31};
    const ListDeviceView edge = {.vblank = true, .blitter_idle = true, .pcm_bound = true,
                                 .fifo_words = 32};
    for (uint32_t mode = 2; mode <= 4; mode++) {
        engine = (ListEngine){0};
        wait_signal(&engine, mode, mode == 4 ? 32 : 0);
        list_events(&engine, &busy, &edge, 1);
        assert(read_reg(&engine, CHANNEL + 0x30) == 16);
    }
    for (uint32_t mode = 3; mode <= 4; mode++) {
        engine = (ListEngine){0};
        wait_signal(&engine, mode, mode == 4 ? 32 : 0);
        list_events(&engine, &edge, &edge, 1);
        assert(read_reg(&engine, CHANNEL + 0x30) == 0);
        list_events(&engine, &edge, &edge, 0);
        assert(read_reg(&engine, CHANNEL + 0x30) == 16);
    }
}

void test_cpu_list_engine(void)
{
    test_list_control();
    test_list_flow_and_irq();
    test_list_copy_and_cancel();
    test_list_ranges_and_stream();
    test_list_reverse_copy();
    test_list_sound_authority();
    test_list_wait_wrap();
    test_list_absolute_arm_edge();
    test_list_device_arm_edge();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
