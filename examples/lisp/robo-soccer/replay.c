/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ui.h"

#include <cons32_gfx.h>
#include <kernel.h>
#include <stddef.h>

typedef enum ReplayScreen { MATCH_SCREEN, PROGRAM_SCREEN, PRIMITIVE_SCREEN } ReplayScreen;

typedef struct Replay {
    SoccerMatch match;
    SoccerSelection selection;
    uint32_t previous, elapsed, cue_until, key_at;
    int32_t last_key, primitive;
    bool playing, hud_dirty, layout_dirty;
    ReplayScreen screen;
    SoccerEvent event;
} Replay;

static const char *opponent_name(int32_t style)
{
    static const char *names[] = {"CHASER", "KEEPER", "SHOOTER"};
    return names[style];
}

static const char *opponent_tree(int32_t style)
{
    static const char *trees[] = {"KICK", "(DANGER KICK GUARD)", "(BEHIND-BALL KICK LINE-UP)"};
    return trees[style];
}

static bool match_hud(const Replay *r)
{
    static const char *cues[] = {"", "GOAL", "REF DROP", "HALFTIME", "FULL TIME"};
    char left[] = "G00  00";
    char right[] = "00  G00";
    char clock[] = "H1  05 SEC";
    const SoccerMatch *m = &r->match;
    soccer_view_digits(left + 1, r->selection.left);
    soccer_view_digits(left + 5, m->score[0]);
    soccer_view_digits(right, m->score[1]);
    soccer_view_digits(right + 5, r->selection.right);
    if (!r->selection.duel) {
        right[2] = 0;
    }
    clock[1] = m->half == 0 ? '1' : '2';
    soccer_view_digits(clock + 4, (m->half_ticks - m->tick + SOCCER_TICKS - 1) / SOCCER_TICKS);
    return soccer_view_fill(48, 56, 544, 25, INK) &&
           soccer_view_text(48, 60, left, MINT) &&
           soccer_view_text(120, 60, r->selection.duel ? right : opponent_name(r->selection.style), CORAL) &&
           (r->selection.duel || soccer_view_text(186, 60, right, CORAL)) &&
           soccer_view_text(284, 60, clock, TYPE) &&
           soccer_view_fill(48, 308, 288, 93, PANEL) &&
           soccer_view_text(62, 321, "MINT ACTION", MUTED) &&
           soccer_view_text(62, 355, "CORAL ACTION", MUTED) &&
           soccer_view_text(168, 321, soccer_action_name(m->last_action[0]), MINT) &&
           soccer_view_text(168, 355, soccer_action_name(m->last_action[1]), CORAL) &&
           soccer_view_text(432, 60, r->event == SOCCER_PLAY ?
                            (r->playing ? "PLAYING" : "PAUSED") : cues[r->event], GOLD);
}

static bool programs(const Replay *r)
{
    char left[] = "MINT    GENERATION 00";
    char right[] = "CORAL   GENERATION 00";
    const SoccerSelection *selected = &r->selection;
    soccer_view_digits(left + 19, selected->left);
    soccer_view_digits(right + 19, selected->right);
    const char *mint = selected->programs[selected->left].text;
    const char *coral = selected->duel ? selected->programs[selected->right].text
                                      : opponent_tree(selected->style);
    const char *coral_title = selected->duel ? right : opponent_name(selected->style);
    if (r->screen == PROGRAM_SCREEN) {
        return soccer_view_program(48, 60, 544, left, mint, 8, MINT) &&
               soccer_view_program(48, 244, 544, coral_title, coral, 8, CORAL);
    }
    return soccer_view_program(346, 91, 246, left, mint, 6, MINT) &&
           soccer_view_program(346, 245, 246, coral_title, coral, 6, CORAL);
}

static bool layout(const Replay *r)
{
    const char *title = r->selection.duel ? "GENERATION DUEL" : "BASELINE MATCH";
    if (r->screen == PRIMITIVE_SCREEN) {
        title = "POLICY PRIMITIVES";
    } else if (r->screen == PROGRAM_SCREEN) {
        title = "LISP PROGRAMS";
    }
    if (!soccer_view_fill(0, 0, 640, 480, INK) || !soccer_view_title(title)) {
        return false;
    }
    if (r->screen == PRIMITIVE_SCREEN) {
        return soccer_view_primitive(r->primitive) &&
               soccer_view_text(48, 460, "[ / ] PRIMITIVE   P PROGRAMS   M MUSIC   Q BACK", MUTED);
    }
    if (!soccer_view_text(48, 443, "A/S MINT GEN   K/L CORAL GEN   D DUEL   P PROGRAMS   E PRIMITIVES", MUTED) ||
        !soccer_view_text(48, 460, "SPACE PLAY/PAUSE   R RESTART   M MUSIC   Q BACK", MUTED)) {
        return false;
    }
    if (r->screen == MATCH_SCREEN &&
        (!soccer_view_fill(48, 91, 288, 220, PANEL) ||
         !soccer_view_text(56, 95, "LIVE 1v1", MINT) || !soccer_pitch_show())) {
        return false;
    }
    return programs(r);
}

static void restart(Replay *r, uint32_t now)
{
    soccer_start(&r->match, r->selection.seed, 0, SOCCER_TRAIN_HALF);
    r->elapsed = 0;
    r->event = SOCCER_PLAY;
    r->previous = now;
    r->playing = r->screen == MATCH_SCREEN;
    r->hud_dirty = true;
}

static void selection_key(Replay *r, int32_t key, uint32_t now)
{
    int32_t last = r->selection.count - 1;
    if (key == 'a' || key == 's') {
        r->selection.left = soccer_clamp(r->selection.left + (key == 'a' ? -1 : 1), 0, last);
    } else if (key == 'k' || key == 'l') {
        r->selection.right = soccer_clamp(r->selection.right + (key == 'k' ? -1 : 1), 0, last);
        r->selection.duel = true;
    } else if (key == 'd') {
        r->selection.duel = !r->selection.duel;
    } else if (key == '1' || key == '2') {
        r->selection.left = key == '1' ? 0 : last;
        r->selection.duel = false;
    }
    restart(r, now);
    r->layout_dirty = true;
}

static bool controls(Replay *r, uint32_t now)
{
    if (!KeyAvail()) {
        return true;
    }
    int32_t key = GetChar();
    if (key >= 'A' && key <= 'Z') {
        key += 'a' - 'A';
    }
    if (key == 'q' || key == 27 || key < 0) {
        return false;
    }
    bool fresh = key != r->last_key || now - r->key_at >= 150u;
    r->last_key = key;
    r->key_at = now;
    if (!fresh) {
        return true;
    }
    if (key == 'p') {
        r->screen = r->screen == PROGRAM_SCREEN ? MATCH_SCREEN : PROGRAM_SCREEN;
        r->playing = false;
        r->layout_dirty = true;
    } else if (key == 'e') {
        if (r->screen == PRIMITIVE_SCREEN) {
            r->screen = PROGRAM_SCREEN;
        } else {
            r->primitive = r->match.last_action[0];
            r->screen = PRIMITIVE_SCREEN;
        }
        r->playing = false;
        r->layout_dirty = true;
    } else if (r->screen == PRIMITIVE_SCREEN && (key == '[' || key == ']')) {
        int32_t count = soccer_view_primitive_count();
        r->primitive = (r->primitive + count + (key == '[' ? -1 : 1)) % count;
        r->layout_dirty = true;
    } else if (key == ' ' && r->screen == MATCH_SCREEN) {
        if (r->match.half == 2) {
            restart(r, now);
        } else {
            r->playing = !r->playing;
            r->hud_dirty = true;
        }
    } else if (key == 'm') {
        soccer_music_toggle();
    } else if (key == 'r' || key == 'a' || key == 's' || key == 'k' || key == 'l' ||
               key == '1' || key == '2' || key == 'd') {
        selection_key(r, key, now);
    }
    return true;
}

static void advance(Replay *r, uint32_t now, uint32_t ms)
{
    if (r->event != SOCCER_PLAY && r->event != SOCCER_FINISH &&
        (int32_t)(now - r->cue_until) >= 0) {
        r->event = SOCCER_PLAY;
        r->hud_dirty = true;
    }
    if (!r->playing) {
        return;
    }
    const SoccerProgram *programs = r->selection.programs;
    const SoccerPolicy *left = &programs[r->selection.left].policy;
    const SoccerPolicy *right = r->selection.duel ? &programs[r->selection.right].policy
                                                : soccer_opponent(r->selection.style);
    r->elapsed += ms * SOCCER_TICKS;
    while (r->elapsed >= 1000u) {
        r->elapsed -= 1000u;
        SoccerEvent event = soccer_tick(&r->match, left, right);
        if (event != SOCCER_PLAY) {
            r->event = event;
            r->hud_dirty = true;
            r->cue_until = now + 650u;
            soccer_music_event(event);
        }
        if (event == SOCCER_FINISH) {
            r->playing = false;
            break;
        }
    }
}

static bool play(Replay *r)
{
    if (!soccer_pitch_setup()) {
        return false;
    }
    restart(r, TimeMs());
    r->layout_dirty = true;
    for (;;) {
        uint32_t now = TimeMs(), age = now - r->previous;
        r->previous = now;
        if (!controls(r, now)) {
            return true;
        }
        soccer_music_service();
        if (r->layout_dirty) {
            if (!layout(r) || !soccer_view_present() || !layout(r)) {
                return false;
            }
            r->layout_dirty = false;
            r->hud_dirty = true;
        }
        if (r->screen == MATCH_SCREEN) {
            int32_t clock = r->match.tick / SOCCER_TICKS;
            advance(r, now, age > 80u ? 80u : age);
            if (r->hud_dirty || clock != r->match.tick / SOCCER_TICKS) {
                if (!match_hud(r) || !soccer_view_present() || !match_hud(r)) {
                    return false;
                }
                r->hud_dirty = false;
            }
            if (!soccer_pitch_draw(&r->match)) {
                return false;
            }
        } else if (gfx_wait_frame(NULL) != CONS32_DEVICE_OK) {
            return false;
        }
    }
}

bool soccer_replay(const SoccerSelection *selection)
{
    Replay replay = {0};
    replay.selection = *selection;
    return play(&replay);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
