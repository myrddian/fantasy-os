/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>

#define RESULT ((volatile uint32_t *)0x1100u)
#define CLIP 2047u
#define COUNT 32768u
enum { READY = 1, RUNNING = 2, DONE = 3, FAILED = 4, VERIFYING };
enum { PRINTING = 1, READING = 2 };
static const char line[] = "Sound playing while the console scrolls";

static void after(SndEdge *out, const SndEdge *base, uint32_t edges)
{
    out->low = base->low + edges;
    out->high = base->high + (out->low < base->low);
}

static bool console_matches(void)
{
    static uint8_t cells[8192];
    int32_t columns, rows;
    ConSize(&columns, &rows);
    if (2 * columns * rows > sizeof cells || ConCells(1, cells, sizeof cells) != 2 * columns * rows) {
        return false;
    }
    const uint8_t *row = cells + 2 * columns * (rows - 2);
    for (uint32_t i = 0; i < sizeof line - 1; i++) {
        if (row[2 * i] != line[i]) {
            return false;
        }
    }
    return true;
}

static bool file_matches(const uint8_t *readback)
{
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < COUNT; i++) {
        if (readback[i] != (uint8_t)(i * 73u + (i >> 5) * 17u + 9u)) {
            return false;
        }
        hash = (hash ^ readback[i]) * 16777619u;
    }
    RESULT[5] = hash;
    return true;
}

static bool play_clip(uint8_t *readback)
{
    static uint8_t samples[4096];
    SndSamplePlay play = {0, 1, CLIP, 0, 0, 65536, 133, 80, 0};
    SndEdge now, start, stop;
    uint32_t effect;

    for (uint32_t i = 0; i < sizeof samples; i++) {
        samples[i] = (uint8_t)(57u + (i & 31u));
    }
    if (snd_init() || snd_sample_upload(samples, sizeof samples, SND_SAMPLE_S16, &play.sample)) {
        return false;
    }
    int32_t columns, rows;
    ConSize(&columns, &rows);
    if (columns < 40 || rows < 2) {
        return false;
    }
    ConGoto(0, rows - 1);
    RESULT[0] = READY;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    (void)*CONS32_MAILBOX_RECEIVE;
    RESULT[0] = RUNNING;
    if (snd_time(&now)) {
        return false;
    }
    after(&start, &now, 3000000);
    after(&stop, &start, 1050000);
    uint32_t begin = TimeEdges();
    if (snd_effect_sample_at(&play, 0, &start, &effect)) {
        return false;
    }
    RESULT[1] = TimeEdges() - begin;
    if (snd_wait(&start)) {
        return false;
    }
    begin = TimeEdges();
    if (snd_update()) {
        return false;
    }
    RESULT[2] = TimeEdges() - begin;
    RESULT[7] = PRINTING;
    begin = TimeEdges();
    Print("%s\n", line);
    RESULT[3] = TimeEdges() - begin;
    RESULT[7] = READING;
    begin = TimeEdges();
    if (FileRead("/SEQDATA.BIN", readback, COUNT) != COUNT) {
        return false;
    }
    RESULT[4] = TimeEdges() - begin;
    RESULT[7] = 0;
    if (snd_wait(&stop) || snd_shutdown()) {
        return false;
    }
    RESULT[0] = VERIFYING;
    RESULT[6] = start.low;
    return console_matches() && file_matches(readback);
}

int main(void)
{
    uint32_t base = PagesTake(8);
    if (base == 0 || !play_clip((uint8_t *)base)) {
        RESULT[0] = FAILED;
        return 1;
    }
    PagesGive(base);
    RESULT[0] = DONE;
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
