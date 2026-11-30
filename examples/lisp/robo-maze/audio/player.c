#include "score.h"
#include "bass.h"

#include <cons32_snd.h>
#include <kernel.h>

#define SCORE_GAIN 212u

static const char *paths[] = {
    "/DEMO/LISP/RMCLOCK.MOD", "/DEMO/LISP/RMGLASS.MOD", "/DEMO/LISP/RMARC.MOD",
    "/DEMO/LISP/RMTITLE.MOD",
};
static enum RmScore playing = RM_SCORE_COUNT;
static bool muted, held;

static void stop_track(void)
{
    if (playing != RM_SCORE_COUNT) {
        rm_bass_stop();
        snd_mod_stop();
        snd_mod_unload();
        playing = RM_SCORE_COUNT;
    }
}

static void play(enum RmScore track)
{
    if (track == playing) {
        return;
    }
    stop_track();
    if (snd_mod_load_begin(paths[track]) != CONS32_DEVICE_OK) {
        return;
    }
    uint32_t omitted = 0;
    Cons32DeviceStatus status;
    do {
        status = snd_mod_load_step(&omitted);
    } while (status == CONS32_DEVICE_PENDING);
    if (status == CONS32_DEVICE_OK) {
        if (omitted == 0 && snd_mod_play() == CONS32_DEVICE_OK) {
            playing = track;
            rm_bass_start();
        } else {
            snd_mod_unload();
        }
    }
}

static void gain(void)
{
    uint32_t level = muted || held ? 0 : SCORE_GAIN;
    snd_set_master(level, level);
}

static void command(int c)
{
    if (c >= RM_SONG && c < RM_SONG + RM_SCORE_COUNT) {
        play(c - RM_SONG);
    } else if (c == RM_MUTE || c == RM_UNMUTE) {
        muted = c == RM_MUTE;
        gain();
    } else {
        if (!muted && !held && c >= RM_CUE && c < RM_CUE + 8) {
            rm_score_effect(c - RM_CUE);
        }
        return;
    }
    ConPutAt(0, 0, playing == RM_SCORE_COUNT ? RM_SILENCE : RM_SONG + playing, c);
}

int main(void)
{
    int32_t width, height;
    ConSize(&width, &height);
    KTaskInfo task;
    if (width != 1 || height != 1 || TaskInfo(TaskId(), &task) != 0 ||
        snd_init() != CONS32_DEVICE_OK) {
        return 1;
    }
    int32_t parent = task.parent;
    gain();
    for (;;) {
        if (TaskInfo(parent, &task) != 0) {
            break;
        }
        if (held != (task.state == TASK_HELD)) {
            held = !held;
            gain();
        }
        while (KeyAvail()) {
            int c = GetChar();
            if (c < 0 || c == RM_QUIT) {
                stop_track();
                snd_shutdown();
                return 0;
            }
            command(c);
        }
        snd_update();
        if (playing != RM_SCORE_COUNT) {
            rm_bass_tick(playing);
        }
        TaskSleep(10);
    }
    stop_track();
    snd_shutdown();
    return 0;
}
