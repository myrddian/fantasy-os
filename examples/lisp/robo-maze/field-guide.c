/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "field-guide.h"
#include "action-preview.h"
#include "board-ui.h"
#include "button.h"
#include "editor-buffer.h"
#include "guide-examples.h"
#include "heading-compass.h"

enum Layout { LEFT = 88, TOP = 9, WIDTH = 35, HEIGHT = 30 };
enum Ink { CANVAS = 32, PANEL, RULE, TEXT, MUTED, MINT, AMBER, CORAL, DEEP };

typedef struct Card {
    const char *signature, *description, *example, *exercise;
} Card;

static const Card cards[TOPICS] = {
    {"(scan distance direction)",
     "Count squares from the bot.\n(scan 0 :centre) is here.\n(scan 1 :ahead) looks ahead.\n"
     "(scan 2 :left) looks two left.\nTry :right or :back, too.",
     "(if (eq (scan 1 :ahead) :wall)\n    :right\n    :forward)",
     "Change :right to :left. Which\nway will it turn at a wall?"},
    {"(heading)",
     "Which way am I facing?\nTurn the robot. Its nose points\nto the number (heading) gives.", 0,
     0},
    {"(target)",
     "Which stop do I need next?\nFirst the answer is :relay.\nOnce you tag it, the "
     "answer\nchanges to :lift.",
     "(if (eq (scan 1 :right)\n        (target))\n    :right :forward)",
     "If the target is on the left,\nwhich way should the bot turn?"},
    {"(defun bot () ...)",
     "Your bot starts on the lit\nsquare, facing north. Watch its\nwheels and the tip of its nose.",
     0, 0},
};

static const RmButton tabs[TOPICS] = {{90, 12, 14, "Scan"},
                                      {105, 12, 14, "Heading"},
                                      {90, 13, 14, "Target"},
                                      {105, 13, 14, "Actions"}};
static const RmButton next_topic = {106, 10, 15, "F1 Next topic"};
static enum GuideTopic topic;
static int shown_topic, shown_example, shown_focus;
static bool focused;

void rm_guide_invalidate(void)
{
    shown_topic = -1;
    shown_example = -1;
    shown_focus = -1;
}

void rm_guide_begin(void)
{
    topic = SCAN;
    focused = false;
    rm_examples_begin();
    rm_compass_reset();
    rm_guide_invalidate();
}

void rm_guide_next_topic(void)
{
    rm_button_press(&next_topic);
    topic = (topic + 1) % TOPICS;
    focused = true;
}

bool rm_guide_leave(void)
{
    bool was_focused = focused;
    focused = false;
    return was_focused;
}

bool rm_guide_arrow(int key)
{
    if (!focused || key < RM_RIGHT || key > RM_UP) {
        return false;
    }
    rm_example_move(topic, (key == RM_RIGHT) - (key == RM_LEFT), (key == RM_DOWN) - (key == RM_UP));
    return true;
}

void rm_guide_click(int px, int py)
{
    int x = px / 8, row = py / 16;
    if (rm_button_hit(&next_topic, x, row)) {
        rm_guide_next_topic();
        return;
    }
    for (int i = 0; i < TOPICS; i++) {
        if (rm_button_hit(&tabs[i], x, row)) {
            rm_button_release();
            topic = i;
            focused = true;
            return;
        }
    }
    if (rm_example_click(topic, x, row)) {
        focused = true;
    } else if (x < LEFT) {
        focused = false;
    }
}

static bool paragraph(int col, int row, const char *text, int ink, int paper)
{
    int width = LEFT + WIDTH - 2 - col;
    char line[WIDTH];
    do {
        int len = 0;
        while (*text && *text != '\n' && len < width) {
            line[len++] = *text++;
        }
        line[len] = 0;
        if (!rm_glyph_row(col, row++, width, ink, paper, false, line)) {
            return false;
        }
        if (*text == '\n') {
            text++;
        }
    } while (*text);
    return true;
}

static bool clear_panel(bool transparent)
{
    for (int row = TOP; row < TOP + HEIGHT; row++) {
        if (!rm_glyph_row(LEFT, row, WIDTH, TEXT, PANEL, transparent, "")) {
            return false;
        }
    }
    return true;
}

void rm_guide_hide(void)
{
    clear_panel(true);
}

static bool draw_card(void)
{
    static const char *titles[] = {"Explore the scan", "Try a compass heading",
                                   "Try the two targets", "Try a motor command"};
    int x = LEFT + 2;
    if (!clear_panel(false) || !paragraph(x, 10, "BOT FIELD GUIDE", MINT, PANEL) ||
        !rm_button_draw(&next_topic, BUTTON_READY)) {
        return false;
    }
    for (int i = 0; i < TOPICS; i++) {
        if (!rm_button_draw(&tabs[i], i == topic ? BUTTON_SELECTED : BUTTON_READY)) {
            return false;
        }
    }
    const Card *card = &cards[topic];
    return paragraph(x, 15, card->signature, MINT, PANEL) &&
           paragraph(x, 16, card->description, TEXT, PANEL) &&
           (!card->example || (paragraph(x, 22, card->example, AMBER, DEEP) &&
                               paragraph(x, 26, card->exercise, TEXT, PANEL))) &&
           paragraph(x, 29, titles[topic], MINT, PANEL);
}

bool rm_guide_tick(void)
{
    if (shown_topic == HEADING) {
        return rm_compass_tick();
    }
    return shown_topic != ACTIONS || rm_preview_tick();
}

bool rm_guide_draw(void)
{
    bool changed = shown_topic != topic;
    if (changed && !draw_card()) {
        return false;
    }
    if (changed || shown_focus != (int)focused) {
        const char *hint = focused ? (topic == SCAN ? "Arrow keys move. Tab to code."
                                                    : "Left / Right. Tab to code.")
                                   : "Click an arrow to try it.";
        if (!paragraph(LEFT + 2, 30, hint, MUTED, PANEL)) {
            return false;
        }
    }
    int index = rm_example_index(topic);
    if ((changed || index != shown_example) && !rm_example_draw(topic)) {
        return false;
    }
    shown_topic = topic;
    shown_example = index;
    shown_focus = focused;
    return rm_guide_tick();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
