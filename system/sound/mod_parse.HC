#include "mod.h"

#include <string.h>

static U32 ModWord(U8 *data)
{
    return ((U32)data[0] << 8) | data[1];
}

static U32 ModChannelCount(U8 *tag)
{
    if (memcmp(tag, "M.K.", 4) == 0 || memcmp(tag, "M!K!", 4) == 0 ||
        memcmp(tag, "4CHN", 4) == 0) {
        return 4;
    }
    return memcmp(tag, "8CHN", 4) == 0 ? 8 : 0;
}

static U0 ModReadInstrument(class ModInstrument *instrument, U8 *record, U32 offset)
{
    instrument->file_offset = offset;
    instrument->length = 2 * ModWord(record + 22);
    instrument->finetune = record[24] & 15;
    instrument->volume = record[25] > 64 ? 64 : record[25];
    instrument->loop_start = 2 * ModWord(record + 26);
    instrument->loop_length = 2 * ModWord(record + 28);
    if (instrument->loop_start >= instrument->length) {
        instrument->loop_length = 0;
    } else if (instrument->loop_length > instrument->length - instrument->loop_start) {
        instrument->loop_length = instrument->length - instrument->loop_start;
    }
    // The device requires at least eight sample points in a loop.
    if (instrument->loop_length < 8) {
        instrument->loop_start = 0;
        instrument->loop_length = 0;
    }
}

MOD_API Bool ModParseHeader(class ModSong *song, U8 *header, U32 file_size)
{
    U32 pattern_count = 0;
    U32 offset;

    memset(song, 0, sizeof(*song));
    if (file_size < MOD_HEADER_BYTES) {
        return false;
    }
    song->channels = ModChannelCount(header + 1080);
    song->order_count = header[950];
    if (song->channels == 0 || song->order_count == 0 || song->order_count > MOD_ORDERS) {
        return false;
    }
    for (U32 index = 0; index < MOD_ORDERS; index++) {
        U32 pattern = header[952 + index];

        if (pattern >= MOD_ORDERS) {
            return false;
        }
        song->orders[index] = pattern;
        if (pattern >= pattern_count) {
            pattern_count = pattern + 1;
        }
    }
    song->pattern_bytes = pattern_count * MOD_ROWS * song->channels * 4;
    offset = MOD_HEADER_BYTES + song->pattern_bytes;
    for (U32 index = 1; index <= MOD_INSTRUMENTS; index++) {
        class ModInstrument *instrument = &song->instrument[index];

        ModReadInstrument(instrument, header + 20 + 30 * (index - 1), offset);
        offset += instrument->length;
    }
    return offset <= file_size;
}

MOD_API Bool ModParse(class ModSong *song, U8 *data, U32 size)
{
    if (!ModParseHeader(song, data, size)) {
        return false;
    }
    song->patterns = data + MOD_HEADER_BYTES;
    return true;
}

MOD_API U32 ModLayout(class ModSong *song, U32 sram_bytes)
{
    U32 used = 0;

    if (sram_bytes > MOD_SAMPLE_RAM_BYTES) {
        sram_bytes = MOD_SAMPLE_RAM_BYTES;
    }
    for (U32 index = 1; index <= MOD_INSTRUMENTS; index++) {
        class ModInstrument *instrument = &song->instrument[index];
        U32 padded = (instrument->length + 3) & ~3u;

        instrument->address = 0;
        instrument->loaded = padded != 0 && padded <= sram_bytes - used;
        if (instrument->loaded) {
            instrument->address = used;
            used += padded;
        }
    }
    return used;
}

MOD_API U0 ModUploadBlock(U32 address, U8 *data, U32 count)
{
    U32 index = 0;

    *CONS32_SOUND_SRAM_ADDR = address;
    for (; count - index >= 4; index += 4) {
        *CONS32_SOUND_SRAM_DATA = (U32)data[index] | ((U32)data[index + 1] << 8) |
                                  ((U32)data[index + 2] << 16) | ((U32)data[index + 3] << 24);
    }
    if (index != count) {
        U32 word = 0;

        for (U32 tail = 0; index + tail < count; tail++) {
            word |= (U32)data[index + tail] << (8 * tail);
        }
        *CONS32_SOUND_SRAM_DATA = word;
    }
}

MOD_API U0 ModUpload(class ModSong *song, U8 *data)
{
    for (U32 index = 1; index <= MOD_INSTRUMENTS; index++) {
        class ModInstrument *instrument = &song->instrument[index];

        if (instrument->loaded) {
            ModUploadBlock(instrument->address, data + instrument->file_offset, instrument->length);
        }
    }
}
