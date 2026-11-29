#include "seq_policy.h"

#if __CONS32_PROFILE__
/* Pinned synchronous reads use MOVEW because one list submission per sector costs
 * more than its transfer saves. */
bool seq_disk_preferred(void)
{
    return false;
}

/* Repaint retains the CPU copy. A separate wait for each text row dominates the copy. */
bool seq_console_preferred(void)
{
    return false;
}
#endif
