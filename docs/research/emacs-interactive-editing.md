<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Interactive editing in packaged CONS-32 EMACS

On a 7,840-byte file, the average time from a paced insert to completed redisplay fell from 609 ms to 334 ms with the undo history full. Moving down one visible row fell from 1,644 ms to 283 ms. Both measurements use the 16 MHz guest clock. The baseline is main at `5529400`.

| Action | Actions measured | Before, total clocks | After, total clocks | Before, ms/action | After, ms/action |
| --- | ---: | ---: | ---: | ---: | ---: |
| First insert | 1 | 7,200,000 | 6,672,000 | 450.00 | 417.00 |
| Paced inserts 1–12 | 12 | 87,360,000 | 64,240,000 | 455.00 | 334.58 |
| Paced inserts 49–60 | 12 | 117,008,000 | 64,080,000 | 609.42 | 333.75 |
| Ctrl-B after the first 12 inserts | 12 | 32,208,000 | 30,960,000 | 167.75 | 161.25 |
| Queue 12 letters in one burst | 1 | 15,648,000 | 15,136,000 | 978.00 | 946.00 |
| Ctrl-N from row 0 to row 1 | 1 | 26,304,000 | 4,528,000 | 1,644.00 | 283.00 |
| Launch from the shell | 1 | 169,536,000 | 175,744,000 | 10,596.00 | 10,984.00 |

The five successive 12-key groups after the change averaged 335, 333, 334, 338 and 334 ms per key. The original disposable-image experiment that bypassed undo entirely measured 320 ms per key for the last group. That experiment used the baseline editor, so the 14 ms difference does not isolate the new undo cost. Startup took 388 ms longer with the new packaged Lisp module.

## Undo and redisplay

Each buffer now holds 16 inverse edits in a circular vector. One replacement takes one slot, so individually paced letters undo separately and one typeahead insert undoes as a unit. Each record captures point, mark and the prior revision. Undoing the first edit after a save restores clean status. Undoing the edit that was saved marks the buffer modified again. Inserting into a full ring replaces one slot. The running total of retained deleted characters lets the editor evict older entries only when a deletion would exceed the character budget.

A full draw records the character length of each visible line. When point leaves the current row, the editor updates that length, paints any pending edit to that row and uses the cached lengths of crossed rows to locate point. The cursor column still accounts for tabs. Crossing a viewport edge, changing the horizontal origin or changing line structure still triggers a full draw.

## Remaining work per keystroke

| First insert, exact entry count | Before | After |
| --- | ---: | ---: |
| Native Lisp dispatcher steps | 823 | 770 |
| Staged native calls | 241 | 219 |
| Logical frame pushes | 251 | 227 |
| Builtin applications | 174 | 159 |
| Cons calls | 377 | 345 |
| Stores through the GC barrier | 5,063 | 4,665 |
| GC shade calls | 6,324 | 5,658 |
| Incremental GC slices | 1,025 | 952 |
| New collections started | 0 | 0 |
| Evaluator pushes / module decodes | 0 / 0 | 0 / 0 |

For the first 12 paced inserts, collector-specific functions accounted for 4,592 of 15,792 running PC samples (29.1%), down from 6,479 of 21,666 (29.9%). The largest individual functions after the change were `lisp_gc_shade` (9.9%), `lisp_object_record` (6.2%) and `lisp_bitmap_has` (5.9%). The latter two serve other callers as well and are excluded from the collector subtotal. `lisp_native_step` itself accounted for 2.8%.

A breakpoint replay of the first insert measured 1,100,174 clocks inside GC slices (16.5% of that key), 1,126,776 inside shading (16.9%), 252,322 inside frame pushes (3.8%) and 148,532 inside the four string-range copies (2.2%). These inclusive times overlap. Incremental tracing, barriers and runtime object checks remain substantial even after eliminating the undo walk. The zero evaluator and module-decoder counts put the remaining per-key cost in the already-loaded native Lisp execution path.

## Reproduction

Run `make bench-emacs` from the repository root. It copies the packaged disk, writes `/WORK/LARGE` with 160 LF-terminated, 49-byte ASCII lines numbered 000–159, boots the kernel for 48 million clocks and types `run emacs /WORK/LARGE` into the shell. The benchmark polls every 16,000 clocks (1 ms) for the updated mode line, the expected hardware cursor and interrupt wait. Each paced input starts only after the preceding redisplay. The burst and Ctrl-N each start from a restored editor-ready snapshot. Ctrl-B starts after the first 12 letters. Host UI and transport time are excluded.

The before/after profile used the original fixture and probes, verified the packaged executable and module against their build artifacts, and sampled one random clock per 4,000-clock window with seed 1. Interrupt waits were counted separately. Running PCs were resolved against the live kernel, EMACS and shell load bases and ELF symbols. The collector subtotal includes `lisp_gc_*`, the gray queue helpers, `shade_region`, `mark_step`, `sweep_step`, `root_pages`, `shade_frame` and `shade_process`. Exact entry counts came from replaying the same first key from the ready snapshot with guest breakpoints and the original clock budget. The separate entry-to-return replay measured inclusive clocks, including callees and interrupt handling.

Run `make test-emacs test-emacs-editing` to exercise undo, scrolling and live command redefinition against the packaged editor.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
