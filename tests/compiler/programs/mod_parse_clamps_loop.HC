// expect: 0xC
// with: ../../../examples/sound/mod_parse.HC
#include "mod_fixture.h"

static U8 Data[1084 + 1024 + 32];
static class ModSong Song;

I32 main()
{
    ModFixture(Data, "4CHN", 1);
    ModFixtureWord(Data + 42, 16);
    ModFixtureWord(Data + 46, 10);
    ModFixtureWord(Data + 48, 20);
    if (!ModParse(&Song, Data, sizeof(Data)) || Song.instrument[1].loop_start != 20) {
        return 0;
    }
    return Song.instrument[1].loop_length;
}
