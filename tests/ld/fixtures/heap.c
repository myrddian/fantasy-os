// A library object that asks for a heap: ld keeps __cc_heap_pages global without --export, so
// the loader can read it (spec/abi/elf-v1.md#merged-objects).
int __cc_heap_pages = 128;

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
