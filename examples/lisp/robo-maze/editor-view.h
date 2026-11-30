#ifndef ROBO_MAZE_EDITOR_VIEW_H
#define ROBO_MAZE_EDITOR_VIEW_H

#include "editor.h"
#include <stdbool.h>

typedef struct EditorBuffer {
    char text[RM_SOURCE_BYTES];
    int length, cursor;
    bool selected, full;
} EditorBuffer;

bool rm_editor_draw(const EditorBuffer *edit, const char *message);
void rm_editor_view_reset(void);

#endif
