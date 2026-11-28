#include "schedule.h"

#define UPDATE_EVENTS 32u
#define EVENT_NONE (-2)
#define EVENT_MOD (-1)

static int32_t next_event(SndEdge *out)
{
    SndEdge effect;
    int32_t index = snd_effect_due(&effect);

    if (snd_mod_due(out)) {
        if (index < 0 || snd_edge_compare(out, &effect) <= 0) {
            return EVENT_MOD;
        }
    }
    if (index < 0) {
        return EVENT_NONE;
    }
    *out = effect;
    return index;
}

Cons32DeviceStatus snd_next_deadline(SndEdge *out)
{
    Cons32DeviceStatus status = snd_owner();
    SndEdge deadline;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    if (next_event(&deadline) == EVENT_NONE) {
        return CONS32_DEVICE_PENDING;
    }
    *out = deadline;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_update(void)
{
    Cons32DeviceStatus status = snd_owner();
    SndEdge now;
    SndEdge deadline;
    int32_t event;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    snd_clock_sample(&now);
    event = next_event(&deadline);
    for (uint32_t count = 0;
         count < UPDATE_EVENTS && event != EVENT_NONE && snd_edge_compare(&deadline, &now) <= 0;
         count++) {
        Cons32DeviceStatus result =
            event == EVENT_MOD ? snd_mod_service() : snd_effect_service(event);

        if (status == CONS32_DEVICE_OK) {
            status = result;
        }
        event = next_event(&deadline);
    }
    if (status == CONS32_DEVICE_OK && event != EVENT_NONE &&
        snd_edge_compare(&deadline, &now) <= 0) {
        return CONS32_DEVICE_PENDING;
    }
    return status;
}
