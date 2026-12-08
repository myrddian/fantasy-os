#ifndef ROBO_MAZE_GUIDE_EXAMPLES_H
#define ROBO_MAZE_GUIDE_EXAMPLES_H

#include <stdbool.h>

enum GuideTopic { SCAN, HEADING, TARGET, ACTIONS, TOPICS };

void rm_examples_begin(void);
int rm_example_index(enum GuideTopic topic);
void rm_example_move(enum GuideTopic topic, int dx, int dy);
bool rm_example_click(enum GuideTopic topic, int col, int row);
bool rm_example_draw(enum GuideTopic topic);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
