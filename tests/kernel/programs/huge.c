/* HUGE, for the session tests: its heap request is larger than the pool of any RAM, 65,536 pages
 * at most (spec/abi/kernel-v2.md#page-pool), so every TaskRun of it fails with -3, as a run in a
 * full system does. */

unsigned int __cc_heap_pages = 65537;

int main(void)
{
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
