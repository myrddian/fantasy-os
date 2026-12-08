/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>

#define RESULT ((volatile uint32_t *)0x1100u)
#define CHECK(ok) do { if (!(ok)) { RESULT[ERROR] = __LINE__; return false; } } while (0)

enum { READY = 1, RUNNING, DONE, FAILED };
enum { PHASE, ERROR, LOAD_EDGES, READY_EDGE, UPDATE, DEADLINE_LO, DEADLINE_HI, SONG_END, WORDS };

static bool prepare(void)
{
    CHECK(snd_init() == 0 && snd_set_master(160, 160) == 0);
    uint32_t start = TimeEdges();
    uint32_t omitted;
    CHECK(snd_mod_load_begin("/MUSIC/TRACKER.MOD") == 0);
    for (uint32_t step = 0; step < 512; step++) {
        Cons32DeviceStatus status = snd_mod_load_step(&omitted);
        if (status == CONS32_DEVICE_OK) {
            RESULT[LOAD_EDGES] = TimeEdges() - start;
            CHECK(omitted == 0);
            return true;
        }
        CHECK(status == CONS32_DEVICE_PENDING);
    }
    CHECK(false);
    return false;
}

static bool drive(void)
{
    CHECK(snd_mod_play() == 0);
    for (;;) {
        SndEdge deadline;
        Cons32DeviceStatus status = snd_next_deadline(&deadline);
        if (status == CONS32_DEVICE_PENDING) {
            break;
        }
        CHECK(status == CONS32_DEVICE_OK && snd_wait(&deadline) == 0);
        RESULT[DEADLINE_LO] = deadline.low;
        RESULT[DEADLINE_HI] = deadline.high;
        RESULT[UPDATE]++;
        CHECK(snd_update() == 0);
    }
    SndModPosition stop;
    CHECK(snd_mod_position(&stop) == 0 && stop.state == SND_MOD_STOPPED);
    RESULT[SONG_END] = TimeEdges();
    RESULT[PHASE] = DONE;
    return true;
}

int main(void)
{
    for (uint32_t i = 0; i < WORDS; i++) {
        RESULT[i] = 0;
    }
    if (prepare()) {
        RESULT[READY_EDGE] = TimeEdges();
        RESULT[PHASE] = READY;
        while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
        }
        uint32_t end = *CONS32_MAILBOX_RECEIVE;
        RESULT[PHASE] = RUNNING;
        if (drive()) {
            SndEdge deadline = {end + 160000, 0};
            snd_wait(&deadline);
            return snd_shutdown() != 0;
        }
    }
    RESULT[PHASE] = FAILED;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
