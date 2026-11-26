#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define MOD_API static
#include "mod_parse.HC"
#include "mod_period.HC"
#include "mod_effects.HC"
#include "mod_tick.HC"

#define DEFAULT_MOD "/MUSIC/TEST.MOD"
#define PATH_BYTES 256
#define SAMPLE_CHUNK 32768
#define EDGES_PER_KERNEL_TICK 160000u
#define CTRL_C 3

static class ModSong Song;
static U8 Patterns[MOD_PATTERN_BYTES];

static Bool ModPath(char *path)
{
    KTaskInfo task;
    U32 length = 0;
    I32 ch;

    TaskInfo(TaskId(), &task);
    if (task.priority == TASK_BACKGROUND) {
        memcpy(path, DEFAULT_MOD, sizeof(DEFAULT_MOD));
        return true;
    }
    "MOD path [%s]: ", DEFAULT_MOD;
    while ((ch = GetChar()) != '\n' && ch != '\r') {
        if (ch == CTRL_C) {
            "\n";
            return false;
        }
        if ((ch == '\b' || ch == 127) && length != 0) {
            length--;
            cons32_putc('\b');
        } else if (ch >= 32 && ch <= 126 && length < PATH_BYTES - 1) {
            path[length++] = ch;
            cons32_putc(ch);
        }
    }
    "\n";
    if (length == 0) {
        memcpy(path, DEFAULT_MOD, sizeof(DEFAULT_MOD));
    } else {
        path[length] = 0;
    }
    return true;
}

static I32 ModLoadPatterns(char *path)
{
    U8 header[MOD_HEADER_BYTES];
    I32 size = FileRead(path, header, sizeof(header));
    I32 read;

    if (size < 0) {
        return size;
    }
    if (!ModParseHeader(&Song, header, size)) {
        return KERR_CORRUPT;
    }
    read = FileReadAt(path, Patterns, Song.pattern_bytes, MOD_HEADER_BYTES);
    if (read != size) {
        return read < 0 ? read : KERR_CORRUPT;
    }
    Song.patterns = Patterns;
    return size;
}

static Bool ModInterrupted()
{
    while (KeyAvail()) {
        if (GetChar() == CTRL_C) {
            return true;
        }
    }
    return false;
}

static I32 ModLoadSamples(char *path, I32 size)
{
    U8 *buffer = malloc(SAMPLE_CHUNK);
    Bool omitted = false;

    if (buffer == NULL) {
        return KERR_NO_SPACE;
    }
    ModLayout(&Song, MOD_SAMPLE_RAM_BYTES);
    for (U32 index = 1; index <= MOD_INSTRUMENTS; index++) {
        class ModInstrument *instrument = &Song.instrument[index];
        U32 length = instrument->length;

        if (!instrument->loaded) {
            omitted = omitted || length != 0;
            continue;
        }
        for (U32 done = 0; done < length; done += SAMPLE_CHUNK) {
            U32 chunk = length - done > SAMPLE_CHUNK ? SAMPLE_CHUNK : length - done;
            I32 read;

            if (ModInterrupted()) {
                free(buffer);
                return 1;
            }
            read = FileReadAt(path, buffer, chunk, instrument->file_offset + done);
            if (read != size) {
                free(buffer);
                return read < 0 ? read : KERR_CORRUPT;
            }
            ModUploadBlock(instrument->address + done, buffer, chunk);
        }
    }
    free(buffer);
    if (omitted) {
        "modplay: sample RAM full; some instruments are silent\n";
    }
    return 0;
}

static U0 ModPlaySong()
{
    U32 origin = TimeMs();
    U32 deadline = 0;
    U32 part = EDGES_PER_KERNEL_TICK - 1;

    ModStart(&Song);
    while (!ModInterrupted()) {
        U32 edges = ModTick(&Song);
        U32 elapsed;

        if (edges == 0) {
            break;
        }
        part += edges;
        deadline += 10 * (part / EDGES_PER_KERNEL_TICK);
        part %= EDGES_PER_KERNEL_TICK;
        elapsed = TimeMs() - origin;
        if ((I32)(deadline - elapsed) > 0) {
            TaskSleep(deadline - elapsed);
        }
    }
    ModStop(&Song);
}

I32 main()
{
    char path[PATH_BYTES];
    I32 size;
    I32 result;

    if (!ModPath(path)) {
        return 0;
    }
    size = ModLoadPatterns(path);
    if (size == KERR_CORRUPT) {
        "modplay: invalid or truncated MOD\n";
        return 1;
    }
    if (size < 0) {
        "modplay: cannot read %s (%d)\n", path, size;
        return 1;
    }
    if (SoundAcquire() != 0) {
        "modplay: sound device busy\n";
        return 1;
    }
    result = ModLoadSamples(path, size);
    if (result > 0) {
        return 0;
    }
    if (result < 0) {
        "modplay: cannot load samples (%d)\n", result;
        return 1;
    }
    "Playing %s (%u channels). Ctrl-C stops playback.\n", path, Song.channels;
    ModPlaySong();
    return 0;
}
