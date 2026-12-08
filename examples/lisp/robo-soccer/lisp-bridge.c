/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "ui.h"

static bool number(LispWorld *world, LispValue *args, int32_t *value, int32_t low, int32_t high)
{
    LispValue word;
    if (!lisp_take(world, args, &word) || (word & 3u) != 0) {
        return false;
    }
    *value = lisp_number(word);
    return *value >= low && *value <= high;
}

static int32_t code(LispWorld *world, LispValue symbol, bool sense)
{
    static const char *senses[] = {
        "BALL-NEAR", "BEHIND-BALL", "DANGER", "BALL-AHEAD", "ALIGNED", "CROWDED",
        "NEAR-SIDEWALL", "BALL-UP", "RACING-HOME"
    };
    int32_t low = sense ? SOCCER_NEAR : 0;
    int32_t high = sense ? SOCCER_SENSE_END : SOCCER_ACTIONS;
    for (int32_t i = low; i < high; i++) {
        const char *name = sense ? senses[i - low] : soccer_action_name(i);
        if (lisp_named(world, symbol, name)) {
            return i;
        }
    }
    return -1;
}

static bool emit(LispWorld *world, LispValue tree, SoccerPolicy *out, uint32_t index)
{
    LispValue op, left, right, rest = tree;
    bool branch = lisp_take(world, &rest, &op);
    int32_t encoded = code(world, branch ? op : tree, branch);
    if (encoded < 0) {
        return false;
    }
    out->nodes[index] = (uint8_t)encoded;
    if (!branch) {
        return true;
    }
    return 2 * index + 2 < SOCCER_NODES && lisp_take(world, &rest, &left) &&
           lisp_take(world, &rest, &right) && rest == LISP_NIL &&
           emit(world, left, out, 2 * index + 1) && emit(world, right, out, 2 * index + 2);
}

static bool policy(LispWorld *world, LispValue *args, SoccerPolicy *out)
{
    LispValue tree;
    return lisp_take(world, args, &tree) && emit(world, tree, out, 0);
}

static bool program_text(LispWorld *world, LispValue value, char *label)
{
    const LispValue *string = lisp_object(world, value, LISP_STRING);
    if (string == NULL || string[0] >= SOCCER_PROGRAM_TEXT) {
        return false;
    }
    for (uint32_t i = 0; i < string[0]; i++) {
        uint32_t ch = string[1 + i];
        label[i] = ch >= 32 && ch <= 126 ? (char)ch : '?';
    }
    label[string[0]] = 0;
    return true;
}

LispValue robo_soccer_eval(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    SoccerPolicy code;
    int32_t seed, style;
    if (!policy(world, &args, &code) || !number(world, &args, &seed, 0, 1000000) ||
        !number(world, &args, &style, 0, 2) || args != LISP_NIL) {
        return lisp_error(world, "program-error: invalid Robo-Soccer match data");
    }
    SoccerResults result;
    soccer_series(&result, &code, seed, style, soccer_ui_service);
    LispValue value = lisp_alloc(world, LISP_VECTOR, 8);
    LispValue *out = lisp_object(world, value, LISP_VECTOR);
    if (out != NULL) {
        out[0] = 7;
        out[1] = lisp_fixnum(result.wins);
        out[2] = lisp_fixnum(result.draws);
        out[3] = lisp_fixnum(result.losses);
        out[4] = lisp_fixnum(result.goal_difference);
        out[5] = lisp_fixnum(result.scored);
        out[6] = lisp_fixnum(result.conceded);
        out[7] = lisp_fixnum(result.drops);
    }
    return value;
}

static bool roster(LispWorld *world, LispValue value, SoccerProgram *programs, int32_t *count)
{
    const LispValue *entries = lisp_object(world, value, LISP_VECTOR);
    if (entries == NULL || entries[0] == 0 || entries[0] > SOCCER_GENERATIONS) {
        return false;
    }
    *count = (int32_t)entries[0];
    for (int32_t i = 0; i < *count; i++) {
        const LispValue *entry = lisp_object(world, entries[1 + i], LISP_VECTOR);
        if (entry == NULL || entry[0] != 2 ||
            !emit(world, entry[1], &programs[i].policy, 0) ||
            !program_text(world, entry[2], programs[i].text)) {
            return false;
        }
    }
    return true;
}

LispValue robo_soccer_replay(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    static SoccerProgram programs[SOCCER_GENERATIONS];
    SoccerSelection selection = {0};
    LispValue entries, duel;
    if (!lisp_take(world, &args, &entries) || !roster(world, entries, programs, &selection.count) ||
        !number(world, &args, &selection.seed, 0, 1000000) ||
        !number(world, &args, &selection.style, 0, 2) ||
        !number(world, &args, &selection.left, 0, selection.count - 1) ||
        !number(world, &args, &selection.right, 0, selection.count - 1) ||
        !lisp_take(world, &args, &duel) || args != LISP_NIL) {
        return lisp_error(world, "program-error: invalid Robo-Soccer replay data");
    }
    selection.programs = programs;
    selection.duel = duel != LISP_NIL;
    return soccer_ui_replay(&selection) ? LISP_TRUE
        : lisp_error(world, "device-error: Robo-Soccer replay failed");
}

static bool generation_view(LispWorld *world, LispValue args)
{
    int32_t generation, points, difference, nodes;
    LispValue value;
    if (!number(world, &args, &generation, 0, 99) || !number(world, &args, &points, 0, 18) ||
        !number(world, &args, &difference, -60, 60) || !number(world, &args, &nodes, 1, 31) ||
        !lisp_take(world, &args, &value) || args != LISP_NIL) {
        return false;
    }
    char label[SOCCER_PROGRAM_TEXT];
    return program_text(world, value, label) &&
           soccer_ui_generation(generation, points, difference, nodes, label);
}

LispValue robo_soccer_screen(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue op;
    if (lisp_take(world, &args, &op)) {
        if (lisp_named(world, op, "OPEN") && args == LISP_NIL && soccer_ui_open()) {
            return LISP_TRUE;
        }
        if (lisp_named(world, op, "CLOSE") && args == LISP_NIL) {
            soccer_ui_close();
            return LISP_TRUE;
        }
        if (lisp_named(world, op, "CANCELLED") && args == LISP_NIL) {
            return soccer_ui_cancelled() ? LISP_TRUE : LISP_NIL;
        }
        if (lisp_named(world, op, "PREVIEW") && args == LISP_NIL) {
            return soccer_ui_preview() ? LISP_TRUE : LISP_NIL;
        }
        if (lisp_named(world, op, "PROGRESS")) {
            int32_t generation, done, size;
            if (number(world, &args, &generation, 0, 99) && number(world, &args, &done, 0, 64) &&
                number(world, &args, &size, 4, 64) && args == LISP_NIL &&
                soccer_ui_progress(generation, done, size)) {
                return LISP_TRUE;
            }
        }
        if (lisp_named(world, op, "GENERATION") && generation_view(world, args)) {
            return LISP_TRUE;
        }
    }
    return lisp_error(world, "device-error: Robo-Soccer screen command failed");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
