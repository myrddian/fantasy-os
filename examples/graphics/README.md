<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Prepared graphics jobs

LIBGFX lets a guest prepare a job early and launch it later. Each job copies its
input during preparation, then keeps one sequencer channel until the guest closes
the handle. Its COPY uses normal bus grants. Poll its status while doing useful CPU
work, or wait with a finite timeout when the result is needed.

## Upload the next room’s tiles

During loading, call `gfx_tile_upload_prepare` with the destination tile index and
word-aligned tile bytes. Once the scene renderer and Blitter are idle, call
`gfx_prepared_start`. Compute the new room’s collision map or update game state
while the tiles copy. Check for DONE, close the handle, then submit a scene that
uses the new tiles. If hardware refuses the copy, inspect the committed word count
and prepare a retry once the lock clears. The runnable example uploads 64 KiB and
checks that the transfer progresses while it builds its collision map.

The benchmark saw a 27% shorter joint upload and computation window with 64 KiB
already staged. The preparation cost reversed the gain when charged to the same
window. For small ordinary uploads, use `gfx_tile_upload`. [Tile benchmark](../../docs/research/sequencer-tile-upload.md)

## Change a room’s palette and display layout together

Use `gfx_display_capture` to start with the current settings. Edit the palette,
presentation, glyph or region fields in that bank, then call `gfx_display_prepare`
with the desired future video frame. Launch with enough lead for the bank to stage
and arm. Check `published` to confirm it reached the frame, then close the handle
after terminal completion. The runnable example changes the scene palette and
presentation origin together and demonstrates cancelling a second armed update.

Use this operation for coordinated frame changes. For a small isolated palette
edit, `gfx_scene_palette_set` has less setup. [Frame publication benchmark](../../docs/research/sequencer-frame-publication.md)

## Run the guest example

```sh
make build/gfx-prepared build/cons32-desktop build/kernel.c32n build/system.img
cp build/system.img build/gfx-prepared.img
build/cons32-disk build/gfx-prepared.img put build/gfx-prepared /BIN/GFXPREP
build/cons32-desktop --disk build/gfx-prepared.img build/kernel.c32n
```

Enter `run gfxprep` at the guest prompt. It reports the copy progress, the target
frame and the armed cancellation result. `make test-libgfx` exercises the same
program on a scratch disk. [Guest source](guest/prepared.c) · [Full API](../../spec/abi/libgfx-v1.md#prepared-graphics-jobs)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
