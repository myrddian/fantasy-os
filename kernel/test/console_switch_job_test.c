/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "switch_fixture.h"

#include "../graphics_lend.h"
#include "../seq_internal.h"
#include "../vcon.h"

/* Ruling G1-R20: the rescue key always works. A graphics sequencer job that pins a raster page
 * refuses any change of RASTER, so Ctrl+Alt+F1 over an owner with such a job first ends the
 * owner's graphics jobs, as a borrow does, and enters text mode once they have drained. While
 * text is shown the owner's new graphics jobs are refused (-6), so nothing can refuse the RASTER
 * of Ctrl+Alt+F12, which gives the display back and lets the owner start jobs again. */

#define PIN_DEVICE 0xF0100000u /* the 1024 x 768 window: the buffered draw page */

#define PIN_WORDS (1024u * 768u / 4u)

/* COPY a whole draw page from RAM, which pins the page while it runs, 65,535 times, then END. */
static const uint32_t pin_list[] = {0x30000000u, 0, 0x6000FFFFu, 0, 0, 0};
static const uint32_t pin_descriptor[] = {0, PIN_DEVICE, PIN_WORDS, 0};

static volatile int32_t step, pinned, ended, refused_new, reopened, pinned_again;

static int32_t open_pin(void)
{
    const SeqConfig config = {pin_list, 3, pin_descriptor, 1, 4u * PIN_WORDS, SEQ_AUTH_GRAPHICS,
                              0,        0};

    return SeqOpen(&config);
}

/* Whether a flagged write of RASTER 0 is refused, as the keys' own write would be. */
static bool raster_pinned(void)
{
    int32_t strict = DeviceFaultStrict(0);
    bool refused;

    *CONS32_VIDEO_RASTER = 0;
    refused = *CONS32_VIDEO_RASTER == 1;
    DeviceFaultStrict((uint32_t)strict);
    *CONS32_VIDEO_RASTER = 1;
    return refused;
}

static void buffer_on(void)
{
    *CONS32_RASTER_BUFFER_CONTROL = CONS32_BUFFER_1024;
    for (uint32_t frames = 0; frames < 10 && !(*CONS32_RASTER_BUFFER_STATUS & 2u); frames++) {
        WaitFrame();
    }
}

static void wait_step(int32_t want)
{
    while (step != want) {
        TaskSleep(10);
    }
}

static void pinning_owner(void)
{
    SeqStatusInfo status;
    int32_t first;
    int32_t second;

    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    switch_fx_take_display();
    buffer_on();
    first = open_pin();
    TaskSleep(30);
    pinned = first > 0 && raster_pinned();
    step = 1;
    wait_step(2); /* Ctrl+Alt+F1 */
    ended = SeqStatus((uint32_t)first, &status) == KERR_INVALID;
    refused_new = open_pin() == KERR_BUSY;
    step = 3;
    wait_step(4); /* Ctrl+Alt+F12 */
    second = open_pin();
    reopened = second > 0;
    TaskSleep(30);
    pinned_again = reopened && raster_pinned();
    step = 5;
    wait_step(6);
    TaskExit(0);
}

/* Up to 200 ms for text mode with console 1 shown, as the tick enters it once the jobs drain. */
static bool text_soon(void)
{
    for (uint32_t waited = 0; waited < 200; waited += 10) {
        if (switch_fx_text() && vcon_shown() == VCON_SYSTEM) {
            return true;
        }
        TaskSleep(10);
    }
    return false;
}

static bool graphics_back(void)
{
    return switch_fx_theme_holds(switch_fx_theme(4)) && *CONS32_PRESENT_KEY == LEND_FX_KEY;
}

bool test_console_switch_pinned(void)
{
    int32_t id;
    bool first_text, first_back, second_text, second_back;

    CHECK(seq_available());
    step = pinned = ended = refused_new = reopened = pinned_again = 0;
    lend_fx_console_display();
    id = TaskSpawnFn(&pinning_owner, "owner", TASK_INTERACTIVE, 1);
    CHECK(id > 0);
    while (step != 1) {
        TaskSleep(10);
    }
    switch_fx_function(1);
    first_text = text_soon();
    step = 2;
    while (step != 3) {
        TaskSleep(10);
    }
    switch_fx_key(SCANCODE_F12);
    first_back = graphics_back();
    step = 4;
    while (step != 5) {
        TaskSleep(10);
    }
    switch_fx_function(1);
    second_text = text_soon();
    switch_fx_key(SCANCODE_F12);
    second_back = graphics_back();
    step = 6;
    CHECK(TaskWait(id) == 0);
    BlitWait();
    lend_fx_tidy();
    return pinned && first_text && ended && refused_new && first_back && reopened && pinned_again &&
           second_text && second_back && graphics_owner() == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
