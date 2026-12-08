/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "synth_clip.h"

bool snd_clip_resolve(const SndSynthEvent *event, uint32_t *control, SndClipWrite *write)
{
    uint32_t reg;
    uint32_t value = event->value;

    switch (event->kind) {
    case SND_SYNTH_FREQUENCY:
        if (value > 0xffffffu) {
            return false;
        }
        reg = 0;
        break;
    case SND_SYNTH_PULSE_WIDTH:
        if (value > 0xfffu) {
            return false;
        }
        reg = 4;
        break;
    case SND_SYNTH_WAVE:
        if ((value & ~0xf0u) != 0 || (value & (value - 1u)) != 0) {
            return false;
        }
        *control = (*control & ~0xf0u) | value;
        reg = 8;
        value = *control;
        break;
    case SND_SYNTH_VOLUME:
        if (value > 255) {
            return false;
        }
        reg = 20;
        break;
    case SND_SYNTH_GATE:
        if (value > 1) {
            return false;
        }
        *control = (*control & ~1u) | value;
        reg = 8;
        value = *control;
        break;
    default:
        return false;
    }
    *write = (SndClipWrite){event->offset, reg, value};
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
