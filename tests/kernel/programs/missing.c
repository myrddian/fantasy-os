/* Imports a function nobody exports, so loading it fails with -10. */

int NoSuchCall(void);

int main(void)
{
    return NoSuchCall();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
