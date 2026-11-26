// expect: 0x301B
// with: ../../../examples/sound/mod_period.HC
#include "../../../examples/sound/mod.h"

I32 main()
{
    if (ModNotePeriod(428, 15) != 431 || ModRate(431) != 12229 ||
        ModNotePeriod(113, 7) != 108 || ModArpeggio(428, 0, 7) != 285 ||
        ModArpeggio(120, 0, 7) != 113) {
        return 0;
    }
    return ModRate(ModNotePeriod(428, 0));
}
