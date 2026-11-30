#ifndef ROBO_MAZE_SCORE_H
#define ROBO_MAZE_SCORE_H

#include <stdint.h>

/* Commands are printable virtual console character events. A synchronous reply
 * puts the playing score in the cell and the command it completed in its attribute. */
#define RM_SONG '0'
#define RM_CUE 'a'
#define RM_MUTE 'M'
#define RM_UNMUTE 'U'
#define RM_QUIT 'Q'
#define RM_SILENCE '-'

void rm_score_effect(int32_t event);

#endif
