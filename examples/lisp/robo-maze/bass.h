#ifndef ROBO_MAZE_BASS_H
#define ROBO_MAZE_BASS_H

enum RmScore { RM_CLOCK, RM_GLASS, RM_ARC, RM_TITLE, RM_SCORE_COUNT };

void rm_bass_start(void);
void rm_bass_tick(enum RmScore score);
void rm_bass_stop(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
