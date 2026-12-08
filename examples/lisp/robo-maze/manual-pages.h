#ifndef ROBO_MAZE_MANUAL_PAGES_H
#define ROBO_MAZE_MANUAL_PAGES_H

typedef struct ManualPage {
    const char *title;
    const char *intro;
    const char *code;
    const char *lesson;
} ManualPage;

enum { RM_FIRST_REPAIR = 5, RM_FIRST_ROBOT = 9 };
extern const ManualPage rm_manual_pages[];
extern const int rm_manual_count;

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
