#ifndef ROBO_MAZE_ACTION_PREVIEW_H
#define ROBO_MAZE_ACTION_PREVIEW_H

#include <stdbool.h>

enum PreviewAction { PREVIEW_FORWARD, PREVIEW_BACK, PREVIEW_LEFT, PREVIEW_RIGHT, PREVIEW_WAIT };
void rm_preview_start(enum PreviewAction action);
bool rm_preview_tick(void);

#endif
