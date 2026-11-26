#include "mod.h"

#include <string.h>

MOD_API U0 ModStop(class ModSong *song)
{
    for (U32 channel = 0; channel < MOD_CHANNELS; channel++) {
        *CONS32_CHANNEL_CONTROL(channel) = 0;
    }
    song->finished = true;
}

MOD_API U0 ModStart(class ModSong *song)
{
    ModStop(song);
    memset(song->track, 0, sizeof(song->track));
    song->order = 0;
    song->row = 0;
    song->tick = 0;
    song->delay = 0;
    song->delayed = false;
    song->speed = 6;
    song->tempo = 125;
    song->finished = false;
    for (U32 channel = 0; channel < song->channels; channel++) {
        U32 side = channel % 4;

        *CONS32_CHANNEL_PAN(channel) = side == 0 || side == 3 ? 64 : 192;
    }
}

static U0 ModPatternLoop(class ModSong *song, class ModTrack *track, U32 count)
{
    if (count == 0) {
        track->loop_row = song->row;
        return;
    }
    if (track->loop_count == 0) {
        track->loop_count = count;
    } else {
        track->loop_count--;
    }
    if (track->loop_count != 0) {
        song->loop_row = track->loop_row;
    }
}

static U0 ModFlowCommand(class ModSong *song, class ModTrack *track)
{
    U32 hi = track->param >> 4;
    U32 lo = track->param & 15;

    switch (track->effect) {
    case 0xB:
        song->jump_order = track->param;
        break;
    case 0xD:
        song->break_row = hi * 10 + lo;
        if (song->break_row >= MOD_ROWS) {
            song->break_row = 0;
        }
        break;
    case 0xE:
        if (hi == 6) {
            ModPatternLoop(song, track, lo);
        } else if (hi == 0xE) {
            song->delay = lo;
        }
        break;
    case 0xF:
        if (track->param == 0) {
            song->finished = true;
        } else if (track->param < 32) {
            song->speed = track->param;
        } else {
            song->tempo = track->param;
        }
        break;
    }
}

static U0 ModReadRow(class ModSong *song)
{
    U32 pattern = song->orders[song->order];
    U8 *cell = song->patterns + (pattern * MOD_ROWS + song->row) * song->channels * 4;

    song->jump_order = -1;
    song->break_row = -1;
    song->loop_row = -1;
    for (U32 channel = 0; channel < song->channels; channel++) {
        ModReadCell(song, channel, cell + channel * 4);
        ModFlowCommand(song, &song->track[channel]);
    }
}

static U0 ModNextRow(class ModSong *song)
{
    if (song->jump_order < 0 && song->break_row < 0) {
        if (song->loop_row >= 0) {
            song->row = song->loop_row;
            return;
        }
        song->row++;
        if (song->row < MOD_ROWS) {
            return;
        }
    }
    song->row = song->break_row >= 0 ? song->break_row : 0;
    song->order = song->jump_order >= 0 ? song->jump_order : song->order + 1;
    if (song->order >= song->order_count) {
        song->order = 0;
    }
    for (U32 channel = 0; channel < song->channels; channel++) {
        song->track[channel].loop_row = 0;
        song->track[channel].loop_count = 0;
    }
}

MOD_API U32 ModTick(class ModSong *song)
{
    if (song->finished) {
        return 0;
    }
    if (song->tick == 0 && !song->delayed) {
        ModReadRow(song);
        if (song->finished) {
            ModStop(song);
            return 0;
        }
    }
    for (U32 channel = 0; channel < song->channels; channel++) {
        ModEffectTick(song, channel);
    }
    song->tick++;
    if (song->tick >= song->speed) {
        song->tick = 0;
        if (song->delay != 0) {
            song->delay--;
            song->delayed = true;
        } else {
            song->delayed = false;
            ModNextRow(song);
        }
    }
    return 40000000u / song->tempo;
}
