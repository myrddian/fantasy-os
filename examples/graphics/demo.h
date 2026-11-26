#ifndef CONS32_GRAPHICS_DEMO_H
#define CONS32_GRAPHICS_DEMO_H

#include <cons32.h>

enum {
    DEMO_SCENE_WIDTH = 320,
    DEMO_SCENE_HEIGHT = 240,
    DEMO_EMBLEM_BASE = 1024,
    DEMO_EMBLEM_TILES = 32,
    DEMO_EMBLEM_SIZE = DEMO_EMBLEM_TILES * 8,
    DEMO_EMBLEM_PIVOT = DEMO_EMBLEM_SIZE / 2,
};

void demo_load_scenery(void);
void demo_load_emblem(void);
void demo_sprite_matrix(uint32_t frame, int32_t matrix[4]);

#endif
