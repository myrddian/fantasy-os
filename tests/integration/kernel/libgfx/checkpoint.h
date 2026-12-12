/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_CHECKPOINT_H
#define CONS32_TEST_LIBGFX_CHECKPOINT_H

#include <cons32.h>
#include <kernel.h>

/* Identity checkpoints for cons32-gfxdiff (Graphics V2 Stage 7, ruling L3). A checkpoint sends
 * 47580000 + n over the binary mailbox, which the kernel does not use, and sleeps a frame at a
 * time until the host answers with the same word. The host composes the screen while the program
 * waits, so nothing is drawn past the checkpoint. Bit 16 of an answer is a test flag that the
 * harness sets only with --skew-second; it is ignored in the match and returned to the caller.
 * Bit 15 of a checkpoint's word tells the harness that the picture may be of one colour, which it
 * otherwise takes for drawing that never reached the display and refuses to compare. */

#define GFX_CHECKPOINT_BASE 0x47580000u
#define GFX_CHECKPOINT_END 0x4758FFFFu
#define GFX_CHECKPOINT_SKEW 0x00010000u
#define GFX_CHECKPOINT_UNIFORM 0x00008000u
/* What a uniform checkpoint with a number outside 1 to 32,766 posts: checkpoint 0, which no run
 * expects, so the harness stops there and prints the word. */
#define GFX_CHECKPOINT_RANGE GFX_CHECKPOINT_BASE

/* Sends word and returns the host's answer to it, flags included. Other words are discarded. */
static uint32_t gfx_checkpoint_word(uint32_t word)
{
    *CONS32_MAILBOX_SEND = word;
    for (;;) {
        while ((*CONS32_MAILBOX_STATUS & 1u) != 0) {
            uint32_t answer = *CONS32_MAILBOX_RECEIVE;
            if ((answer & ~GFX_CHECKPOINT_SKEW) == word) {
                return answer;
            }
        }
        WaitFrame();
    }
}

/* Checkpoint n, from 1 to 32,766. Returns 1 when the answer carried the skew flag, else 0. */
static int32_t gfx_checkpoint(uint32_t n)
{
    uint32_t answer = gfx_checkpoint_word(GFX_CHECKPOINT_BASE + (n & 0x7FFFu));
    return (answer & GFX_CHECKPOINT_SKEW) != 0 ? 1 : 0;
}

/* Checkpoint n, from 1 to 32,766, over a picture that may be of one colour, for the programs
 * that show one: they define GFX_CHECKPOINT_WITH_UNIFORM before they include this header. Number
 * 32,767 with the flag would be GFX_CHECKPOINT_END, which ends the run, and a larger one would
 * wrap. Such a number fails at once and by name: the program prints it and posts
 * GFX_CHECKPOINT_RANGE, which the harness reports as a word it did not expect, and the program
 * then waits for an answer that never comes. */
#ifdef GFX_CHECKPOINT_WITH_UNIFORM
static void gfx_checkpoint_uniform(uint32_t n)
{
    if (n == 0 || n > 0x7FFEu) {
        Print("GFX checkpoint %u: a uniform checkpoint is numbered 1 to 32766\n", n);
        (void)gfx_checkpoint_word(GFX_CHECKPOINT_RANGE);
        return;
    }
    (void)gfx_checkpoint_word(GFX_CHECKPOINT_BASE + GFX_CHECKPOINT_UNIFORM + n);
}
#endif

/* Tells the host that the program reached its last checkpoint. */
static void gfx_checkpoints_end(void)
{
    (void)gfx_checkpoint_word(GFX_CHECKPOINT_END);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
