/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

static uint32_t first_frame, second_frame, first_sample, second_sample;
static bool sound_waiting;
static __shared bool killed_frame_woke;

static void frame_one(void)
{
    first_sample = *CONS32_VIDEO_FRAME;
    first_frame = WaitFrame();
}

static void frame_two(void)
{
    second_sample = *CONS32_VIDEO_FRAME;
    second_frame = WaitFrame();
}

static void doomed_frame(void)
{
    WaitFrame();
    killed_frame_woke = true;
}

/* A timer tick may preempt a new task before it enters the event wait. */
static void wait_until_blocked(int32_t id)
{
    KTaskInfo info;
    uint32_t attempt;

    for (attempt = 0; attempt < 4u; attempt++) {
        TaskYield();
        CHECK(TaskInfo(id, &info) == 0);
        if (info.state == TASK_BLOCKED) {
            return;
        }
    }
    CHECK(false);
}

/* A real vblank can be delivered as soon as the child registers, including before the
 * spawn returns. Hold just that IRQ source until the blocked waiter has been killed. */
static void cancel_frame_waiter(void)
{
    int32_t dead;

    kernel_lock();
    CHECK((*CONS32_IRQ_ENABLE & CONS32_IRQ_VBLANK) != 0);
    *CONS32_IRQ_ENABLE &= ~CONS32_IRQ_VBLANK;
    kernel_unlock();
    dead = TaskSpawnFn(doomed_frame, "doomed-frame", TASK_SYSTEM, 1);
    CHECK(dead > 1);
    wait_until_blocked(dead);
    CHECK(TaskKill(dead) == 0);
    kernel_lock();
    *CONS32_IRQ_ENABLE |= CONS32_IRQ_VBLANK;
    kernel_unlock();
}

static void frame_waits(void)
{
    int32_t left, right;

    cancel_frame_waiter();
    left = TaskSpawnFn(frame_one, "first-frame", TASK_SYSTEM, 1);
    right = TaskSpawnFn(frame_two, "second-frame", TASK_SYSTEM, 1);
    CHECK(left > 1 && right > 1);
    CHECK(TaskWait(left) == 0 && TaskWait(right) == 0);
    CHECK(first_frame == first_sample + 1 && second_frame == second_sample + 1 && !killed_frame_woke);
    RESULT[9] = first_frame;
}

static void sound_start(uint32_t lane, uint32_t points)
{
    *CONS32_CHANNEL_START(lane) = 0;
    *CONS32_CHANNEL_LENGTH(lane) = points;
    *CONS32_CHANNEL_LOOP_LENGTH(lane) = 0;
    *CONS32_CHANNEL_RATE(lane) = 0x10000u;
    *CONS32_CHANNEL_VOLUME(lane) = 100;
    *CONS32_CHANNEL_PAN(lane) = 128;
    *CONS32_CHANNEL_CONTROL(lane) = CONS32_CHANNEL_IRQ | CONS32_CHANNEL_PLAY;
}

static void doomed_sound_wait(void)
{
    CHECK(SoundAcquire() == 0);
    *CONS32_CHANNEL_CONTROL(7) = CONS32_CHANNEL_IRQ;
    sound_waiting = true;
    SoundWait(128u);
    CHECK(false);
}

static void trapped_sound(void)
{
    CHECK(SoundAcquire() == 0);
    sound_start(6, 6);
    CHECK(SoundWait(64u) == 64);
    *(volatile uint32_t *)0xf0060000u = 1;
}

static void sound_waits(void)
{
    int32_t doomed = TaskSpawnFn(doomed_sound_wait, "doomed-snd", TASK_SYSTEM, 1);

    CHECK(SoundWait(1) == KERR_BUSY && SoundWait(0) == KERR_INVALID && doomed > 1);
    wait_until_blocked(doomed);
    CHECK(sound_waiting && TaskKill(doomed) == 0);
    int32_t trapped = TaskSpawnFn(trapped_sound, "trapped-snd", TASK_SYSTEM, 1);

    CHECK(trapped > 1 && TaskWait(trapped) == -1 && SoundAcquire() == 0);
    CHECK(SoundWait(1) == KERR_INVALID && SoundWait(256) == KERR_INVALID);
    *CONS32_SOUND_STATUS = 255;
    *CONS32_SOUND_SRAM_ADDR = 0;
    for (uint32_t i = 0; i < 8; i++) {
        *CONS32_SOUND_SRAM_DATA = 0x4040c0c0u;
    }

    *CONS32_IRQ_ENABLE &= ~CONS32_IRQ_SOUND;
    sound_start(0, 8);
    sound_start(1, 8);
    CHECK(SleepEdges(10000) == 0);
    CHECK((*CONS32_SOUND_STATUS & 3u) == 3 && (*CONS32_IRQ_PENDING & CONS32_IRQ_SOUND) != 0);
    CHECK(SoundWait(1) == 1);
    CHECK((*CONS32_SOUND_STATUS & 3u) == 2 && (*CONS32_IRQ_PENDING & CONS32_IRQ_SOUND) != 0);
    *CONS32_IRQ_ENABLE |= CONS32_IRQ_SOUND;
    CHECK(SleepEdges(20000) == 0);
    CHECK((*CONS32_SOUND_STATUS & 3u) == 2 && (*CONS32_IRQ_PENDING & CONS32_IRQ_SOUND) == 0);

    sound_start(0, 32);
    CHECK(SoundWait(1) == 1);
    CHECK((*CONS32_SOUND_STATUS & 3u) == 2 && SoundWait(2) == 2);
    CHECK((*CONS32_SOUND_STATUS & 3u) == 0);
    RESULT[10] = 3;
}

void event_waits(void)
{
    frame_waits();
    sound_waits();
}

/* The host checks the live CPU bus and times a real device tick to two ACKs
 * and one STATUS clear. Keep the first samples and queue insertions locked. */
void irq_edge_races(void)
{
    kernel_lock();
    uint32_t frame = *CONS32_VIDEO_FRAME;
    RESULT[14] = 1;
    CHECK(WaitFrame() == frame + 2u);
    RESULT[14] = 2;
    CHECK(SoundAcquire() == 0);
    sound_start(0, 32);
    CHECK(SoundWait(1) == 1);
    CHECK((*CONS32_SOUND_STATUS & 5u) == 5u);
    CHECK(SoundWait(5) == 5);
    CHECK((*CONS32_SOUND_STATUS & 5u) == 0);
    RESULT[14] = 3;
    kernel_unlock();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
