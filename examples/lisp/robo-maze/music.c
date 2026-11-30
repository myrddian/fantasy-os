#include "music.h"
#include "bass.h"
#include "audio/score.h"

#include <kernel.h>

static const char *names[] = {"Clockwork Courier", "Glass Relay", "Arc Furnace", "Raster Bloom"};
static int32_t console, lifetime, player;
static uint32_t player_entry;
static int playing = RM_SCORE_COUNT;
static bool muted;

static bool alive(void)
{
    KTaskInfo task;
    return player > 0 && TaskInfo(player, &task) == 0 && task.parent == TaskId() &&
           task.entry == player_entry;
}

static bool send(int command)
{
    return player > 0 && ConPush(console, 0x07000000u | (uint32_t)command) == 0;
}

/* Effects use the event queue directly. Track changes and mute wait for the
 * player's reply so a paused HUD reports the actual sound device state. */
static bool request(int command)
{
    uint32_t before = ConChanged(console);
    if (!send(command)) {
        return false;
    }
    uint8_t cell[2];
    while (alive()) {
        if (ConCells(console, cell, sizeof(cell)) != sizeof(cell)) {
            break;
        }
        if (cell[1] == command && ConChanged(console) != before) {
            int score = (int)cell[0] - RM_SONG;
            playing = score >= 0 && score < RM_SCORE_COUNT ? score : RM_SCORE_COUNT;
            return true;
        }
        TaskSleep(10);
    }
    playing = RM_SCORE_COUNT;
    return false;
}

void rm_audio_open(void)
{
    if (player > 0) {
        return;
    }
    console = ConCreate(1, 1);
    lifetime = PipeCreate();
    if (console > 0 && lifetime > 0 && ConChildren(console) == 0) {
        /* RMSCORE reads its private console. The owned pipe binds its lifetime:
         * the kernel cancels the endpoint on any game exit, including a trap. */
        player = TaskRunArgs("/DEMO/RMSCORE", "", 0, TASK_SYSTEM, 0, lifetime);
        ConChildren(0);
        KTaskInfo task;
        if (player > 0 && TaskInfo(player, &task) == 0) {
            player_entry = task.entry;
            PipeStart();
            return;
        }
    }
    rm_audio_close();
}

void rm_audio_close(void)
{
    if (player > 0) {
        while (alive() && !send(RM_QUIT)) {
            TaskSleep(10);
        }
        PipeWait(lifetime, false);
    }
    if (lifetime > 0) {
        PipeClose(lifetime);
    }
    if (console > 0) {
        ConFree(console);
    }
    player = 0;
    lifetime = 0;
    console = 0;
    playing = RM_SCORE_COUNT;
    muted = false;
}

void rm_audio_title(void)
{
    request(RM_SONG + RM_TITLE);
}

void rm_audio_floor(uint32_t floor)
{
    if (floor != 0) {
        int track = (floor - 1u) % RM_TITLE;
        if (playing != track) {
            request(RM_SONG + track);
        }
    }
}

void rm_audio_event(int32_t event)
{
    if (!muted && event >= 0 && event < 8) {
        send(RM_CUE + event);
    }
}

void rm_audio_mute(void)
{
    if (request(muted ? RM_UNMUTE : RM_MUTE)) {
        muted = !muted;
    }
}

const char *rm_track_name(void)
{
    if (playing == RM_SCORE_COUNT || !alive()) {
        return "No signal";
    }
    return muted ? "Muted" : names[playing];
}
