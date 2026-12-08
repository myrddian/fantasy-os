#ifndef RAILBALL_ARENA_SOUND_H
#define RAILBALL_ARENA_SOUND_H

#include <stdbool.h>
#include <stdint.h>

enum ArenaClip { SCORE, EFFORT, OOF, CHEER, ONE, TWO, THREE, PA_GO, PA_GOAL, ARENA_CLIPS };

bool arena_sound_load(void);
void arena_clip(enum ArenaClip clip, uint32_t volume, uint32_t pan, uint32_t rate);
void arena_music_gain(uint32_t volume);

#endif
