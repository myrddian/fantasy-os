/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"
#include "board-ui.h"
#include "control.h"
#include "editor.h"
#include "manual.h"
#include "music.h"
#include "slots.h"
#include "view.h"

#include <cons32.h>
#include <kernel.h>
#include <string.h>

static bool pilot_editor(LispWorld *world, const char *source, LispValue champion, char *notice)
{
    char error[RM_MESSAGE_BYTES] = {0};
    int fault = -1;
    if (source == NULL) {
        rm_report(notice, "Editor: ", world->error);
        world->error = NULL;
        return false;
    }
    rm_notice(champion == LISP_UNBOUND
                  ? "Edit your pilot, then apply or run it."
                  : "Champion ready. Apply to fly this pilot, or Esc to keep yours.");
    rm_editor_begin(source);
    for (;;) {
        int choice = rm_editor_edit(error, fault);
        if (choice == RM_EDIT_CANCEL) {
            rm_editor_hide();
            rm_report(notice, "Edit cancelled", NULL);
            return false;
        }
        rm_notice("Compiling pilot with system Lisp...");
        error[0] = 0;
        if (rm_install_source(world, rm_editor_text(), error, &fault)) {
            if (champion != LISP_UNBOUND) {
                lisp_assign_dynamic(world, lisp_intern(world, "*RM-CHAMPION*", 13), champion);
            }
            rm_editor_hide();
            rm_report(notice,
                      choice == RM_EDIT_RUN ? "Pilot compiled / running"
                                            : "Pilot compiled / paused",
                      NULL);
            return choice == RM_EDIT_RUN;
        }
        rm_notice("Fix the error in your draft, then press F2. F4 opens the manual.");
    }
}

static void choose_seed(LispWorld *world, char *notice)
{
    char digits[12] = {0};
    char prompt[RM_MESSAGE_BYTES];
    uint32_t seed = 0, length = 0;
    for (;;) {
        rm_report(prompt, "New run seed (0..536870911)   Enter starts / Esc cancels   > ", digits);
        rm_notice(prompt);
        int key = rm_read_control(false);
        if (key == 'q' || key == 27) {
            rm_report(notice, "Kept current run", NULL);
            return;
        }
        if ((key == '\r' || key == '\n') && length != 0) {
            char form[40] = "(new-run ";
            strcat(form, digits);
            strcat(form, ")");
            rm_eval(world, form);
            if (world->error != NULL) {
                rm_report(notice, "New run failed: ", world->error);
                world->error = NULL;
            } else {
                rm_board_reset();
                rm_report(notice, "New run / seed ", digits);
            }
            return;
        }
        if ((key == 8 || key == 127) && length != 0) {
            digits[--length] = 0;
            seed /= 10u;
        } else if (key >= '0' && key <= '9') {
            uint32_t digit = (uint32_t)(key - '0');
            if (length < 9 && seed <= ((uint32_t)LISP_FIX_MAX - digit) / 10u) {
                digits[length++] = (char)key;
                digits[length] = 0;
                seed = seed * 10 + digit;
            }
        }
    }
}

static bool train(LispWorld *world, char *notice)
{
    rm_notice("Training pilots on two seeded factory floors...");
    LispValue champion =
        rm_eval(world, "(let ((*rm-champion* 0)) (evolve (aref *factory* 0) 2 10) *rm-champion*)");
    if (world->error != NULL) {
        rm_report(notice, "Training failed: ", world->error);
        world->error = NULL;
        return false;
    }
    return pilot_editor(world, "(defun bot ()\n  (evolved-bot))", champion, notice);
}

static void restart_floor(LispWorld *world, char *notice)
{
    rm_eval(world, "(rm-restart-floor)");
    if (world->error == NULL) {
        rm_board_reset();
        rm_report(notice, "Floor restarted. N steps your pilot from the dock.", NULL);
    } else {
        rm_report(notice, "Restart failed: ", world->error);
        world->error = NULL;
    }
}

static void save_game(LispWorld *world, char *notice)
{
    rm_notice("Saving pilot, memory and factory...");
    bool saved = lisp_band_save(world, "STATUS");
    if (saved) {
        LispValue state = rm_binding(world, "*FACTORY*");
        const LispValue *v = lisp_object(world, state, LISP_VECTOR);
        if (v != NULL && v[0] == 8) {
            rm_slot_describe(world->band_generation, lisp_number(v[1]), lisp_number(v[2]),
                             lisp_number(v[6]));
        }
    }
    rm_report(notice, saved ? "Game saved" : "Save failed: ", world->error);
    world->error = NULL;
}

int rm_game(LispWorld *world, bool warm)
{
    bool running = false;
    int event = -1;
    char notice[RM_MESSAGE_BYTES];
    rm_report(notice,
              warm ? "Game restored" : "Tag the relay, then the star lift. E edits your pilot.",
              NULL);
    while (rm_render_world(world, event, running) && rm_notice(notice)) {
        event = -1;
        int key = rm_read_control(running);
        if (running && (key == 'e' || key == 't' || key == 'g' || key == 'h' || key == 's')) {
            running = false;
            if (!rm_render_world(world, -1, false)) {
                break;
            }
        }
        if (key == 'q') {
            rm_view_close();
            return 0;
        } else if (key == ' ' || key == 27) {
            running = key == ' ' && !running;
            rm_report(notice, running ? "Pilot running" : "Pilot paused", NULL);
        } else if (key == 0 || key == 'n') {
            event = rm_decision(world, notice);
            if (event < 0) {
                running = false;
            }
        } else if (key == 'r') {
            running = false;
            restart_floor(world, notice);
        } else if (key == 'e') {
            running = pilot_editor(world, rm_installed_source(world), LISP_UNBOUND, notice);
        } else if (key == 't') {
            running = train(world, notice);
        } else if (key == 'm') {
            rm_audio_mute();
        } else if (key == 'g') {
            choose_seed(world, notice);
        } else if (key == 's') {
            save_game(world, notice);
        } else if (key == 'h') {
            if (!rm_manual_show(false)) {
                break;
            }
        }
    }
    rm_view_close();
    Print("Robo Maze display unavailable\n");
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
