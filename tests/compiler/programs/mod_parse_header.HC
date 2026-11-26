// expect: 0x08024008
// with: ../../../examples/sound/mod_parse.HC
#include "mod_fixture.h"

static U8 Data[1084 + 3 * 2048 + 64];
static class ModSong Song;

I32 main()
{
    ModFixture(Data, "8CHN", 2);
    Data[953] = 1;
    Data[1079] = 2; // Inactive entries still determine the initial sample offset.
    ModFixtureWord(Data + 42, 32);
    ModFixtureWord(Data + 46, 4);
    ModFixtureWord(Data + 48, 12);
    if (ModParse(&Song, Data, sizeof(Data) - 1) ||
        !ModParse(&Song, Data, sizeof(Data)) ||
        Song.instrument[1].file_offset != 7228 || Song.instrument[1].loop_length != 24) {
        return 0;
    }
    return (Song.channels << 24) | (Song.order_count << 16) |
           (Song.instrument[1].length << 8) | Song.instrument[1].loop_start;
}
