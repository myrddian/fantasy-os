/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "schedule.h"

int32_t snd_edge_compare(const SndEdge *left, const SndEdge *right)
{
    if (left->high != right->high) {
        return left->high < right->high ? -1 : 1;
    }
    if (left->low != right->low) {
        return left->low < right->low ? -1 : 1;
    }
    return 0;
}

void snd_edge_add(const SndEdge *left, const SndEdge *right, SndEdge *out)
{
    uint32_t low = left->low + right->low;
    uint32_t high = left->high + right->high + (low < left->low);

    out->low = low;
    out->high = high;
}

void snd_edge_add_word(SndEdge *edge, uint32_t word)
{
    edge->low += word;
    edge->high += edge->low < word;
}

void snd_edge_subtract(const SndEdge *left, const SndEdge *right, SndEdge *out)
{
    uint32_t high = left->high - right->high - (left->low < right->low);
    uint32_t low = left->low - right->low;

    out->low = low;
    out->high = high;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
