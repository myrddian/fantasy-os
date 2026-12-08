#include "ui.h"

int main(void)
{
    static const SoccerProgram programs[] = {
        {{{SOCCER_CHASE}}, "CHASE"},
        {{{SOCCER_WALL, SOCCER_KICK, SOCCER_INTERCEPT}}, "(NEAR-SIDEWALL KICK INTERCEPT)"},
    };
    const SoccerSelection selection = {
        .programs = programs,
        .count = 2,
        .seed = 1112,
        .left = 1,
        .duel = true,
    };
    return soccer_ui_replay(&selection) ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
