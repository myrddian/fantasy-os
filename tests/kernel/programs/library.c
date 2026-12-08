/* No main and no top-level statements: a library object, which TaskRun refuses with -9. */

int LibraryHelper(int x)
{
    return x + 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
