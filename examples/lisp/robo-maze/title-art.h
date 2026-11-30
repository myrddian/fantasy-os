#ifndef ROBO_MAZE_TITLE_ART_H
#define ROBO_MAZE_TITLE_ART_H

#include <stdbool.h>
#include <stdint.h>

bool rm_title_art_open(void);
void rm_title_animate(uint32_t ms);
void rm_title_art_close(void);

#endif
