/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "guide-examples.h"
#include "action-preview.h"
#include "board-ui.h"
#include "button.h"
#include "heading-compass.h"

enum { GRID_TOP = 31, EXAMPLE_WIDTH = 31 };
enum Ink { INK = 32, PAPER, RULE, TEXT, MUTED, MINT, AMBER };

typedef struct Example {
    const char *label, *caption, *code, *result;
} Example;

static const Example targets[] = {
    {"Before the relay", "The relay is waiting for you.", "(target)", "=> :relay"},
    {"After the relay", "Relay tagged! Find the lift.", "(target)", "=> :lift"},
};

static const Example actions[] = {
    {"Forward", "Watch the wheels roll ahead.", "(defun bot () :forward)",
     "Move one square north."},
    {"Back", "Watch it reverse.", "(defun bot () :back)", "Move one square south."},
    {"Turn left", "Watch its nose point left.", "(defun bot () :left)", "Stay here and face west."},
    {"Turn right", "Watch its nose point right.", "(defun bot () :right)",
     "Stay here and face east."},
    {"Wait", "Watch the bot hold still.", "(defun bot () :wait)", "Stay here and face north."},
};

static const struct {
    const Example *items;
    int count;
} sets[TOPICS] = {{0, SCAN_SIDE * SCAN_SIDE},
                  {0, 0},
                  {targets, sizeof(targets) / sizeof(targets[0])},
                  {actions, sizeof(actions) / sizeof(actions[0])}};

typedef struct Arrow {
    RmButton button;
    int dx, dy;
} Arrow;

static const Arrow scan_pad[] = {{{105, 31, 9, RM_ARROW_UP " Ahead"}, 0, -1},
                                 {{101, 33, 8, RM_ARROW_LEFT " Left"}, -1, 0},
                                 {{110, 33, 10, "Right " RM_ARROW_RIGHT}, 1, 0},
                                 {{105, 35, 9, RM_ARROW_DOWN " Back"}, 0, 1}};
static const Arrow browse[] = {{{90, 32, 4, RM_ARROW_LEFT}, -1, 0},
                               {{117, 32, 4, RM_ARROW_RIGHT}, 1, 0}};
static int index_by_topic[TOPICS];

void rm_examples_begin(void)
{
    for (int i = 0; i < TOPICS; i++) {
        index_by_topic[i] = 0;
    }
    index_by_topic[SCAN] = SCAN_SIDE + 2;
}

int rm_example_index(enum GuideTopic topic)
{
    return index_by_topic[topic];
}

static int next_index(enum GuideTopic topic, int dx, int dy)
{
    int i = index_by_topic[topic];
    if (topic == SCAN) {
        int x = i % SCAN_SIDE + dx, y = i / SCAN_SIDE + dy;
        return x >= 0 && x < SCAN_SIDE && y >= 0 && y < SCAN_SIDE ? y * SCAN_SIDE + x : i;
    }
    int count = sets[topic].count;
    return i + dx >= 0 && i + dx < count ? i + dx : i;
}

static const Arrow *arrows(enum GuideTopic topic, int *count)
{
    if (topic == SCAN) {
        *count = sizeof(scan_pad) / sizeof(scan_pad[0]);
        return scan_pad;
    }
    *count = sizeof(browse) / sizeof(browse[0]);
    return browse;
}

static bool enabled(enum GuideTopic topic, const Arrow *a)
{
    return topic == HEADING || next_index(topic, a->dx, a->dy) != index_by_topic[topic];
}

static bool press_arrow(enum GuideTopic topic, const Arrow *a)
{
    if (!enabled(topic, a)) {
        return false;
    }
    rm_button_press(&a->button);
    if (topic == HEADING) {
        rm_compass_turn(a->dx);
    } else {
        index_by_topic[topic] = next_index(topic, a->dx, a->dy);
    }
    return true;
}

void rm_example_move(enum GuideTopic topic, int dx, int dy)
{
    int count;
    const Arrow *pad = arrows(topic, &count);
    for (int i = 0; i < count; i++) {
        if (pad[i].dx == dx && pad[i].dy == dy) {
            press_arrow(topic, &pad[i]);
            return;
        }
    }
}

bool rm_example_click(enum GuideTopic topic, int col, int row)
{
    int x = col - SCAN_X;
    if (topic == SCAN && x >= 0 && x < 2 * SCAN_SIDE && row >= GRID_TOP &&
        row < GRID_TOP + SCAN_SIDE) {
        rm_button_release();
        index_by_topic[topic] = (row - GRID_TOP) * SCAN_SIDE + x / 2;
        return true;
    }
    int count;
    const Arrow *pad = arrows(topic, &count);
    for (int i = 0; i < count; i++) {
        const Arrow *a = &pad[i];
        if (rm_button_hit(&a->button, col, row)) {
            return press_arrow(topic, a);
        }
    }
    return false;
}

bool rm_example_draw(enum GuideTopic topic)
{
    int count, current = index_by_topic[topic];
    const Arrow *pad = arrows(topic, &count);
    for (int i = 0; i < count; i++) {
        const Arrow *a = &pad[i];
        if (!rm_button_draw(&a->button, enabled(topic, a) ? BUTTON_READY : BUTTON_DISABLED)) {
            return false;
        }
    }
    if (topic == SCAN) {
        return rm_scan_example(GRID_TOP, current);
    }
    if (topic == HEADING) {
        return rm_compass_draw() &&
               rm_glyph_row(90, 34, EXAMPLE_WIDTH, AMBER, PAPER, false, "(if (= (heading) 1)") &&
               rm_glyph_row(90, 35, EXAMPLE_WIDTH, AMBER, PAPER, false, "    :forward :right)");
    }
    if (topic == ACTIONS) {
        rm_preview_start(current);
        if (!rm_preview_tick()) {
            return false;
        }
    }
    const Example *e = &sets[topic].items[current];
    return rm_glyph_row(SCAN_X + 6, 32, 20, TEXT, PAPER, false, e->label) &&
           rm_glyph_row(SCAN_X, 35, EXAMPLE_WIDTH, TEXT, PAPER, false, e->caption) &&
           rm_glyph_row(SCAN_X, 37, EXAMPLE_WIDTH, MINT, PAPER, false, e->code) &&
           rm_glyph_row(SCAN_X, 38, EXAMPLE_WIDTH, AMBER, PAPER, false, e->result);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
