#include "../../kernel/seq_policy.h"

#if __CONS32_PROFILE__
/* Exercise the existing public calls with the experimental private backends admitted. */
bool seq_disk_preferred(void)
{
    return true;
}

bool seq_console_preferred(void)
{
    return true;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
