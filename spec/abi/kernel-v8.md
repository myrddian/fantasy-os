<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel ABI v8

Kernel ABI v8 lets a task ask where its output goes. It extends [kernel v7](kernel-v7.md)
without changing any shim address, the info block or the task record. The new export follows
`ConRows`, the last export of [kernel v6](kernel-v6.md#exports), so no earlier shim moves.

## Exports

| Export | Contract |
| --- | --- |
| `Bool PipeOutputAttached()` | True when the caller's output is attached to a pipe stream: by the shell's pipeline, by a redirect through `PipeToFile`, or by the caller's own `PipeOutput(id)`. False when its output goes to its console. |

The prototype is `bool PipeOutputAttached(void)` in `<kernel.h>`. It is the output-side twin of
`PipeInput`, and it reads only the caller's own task record, so it takes no lock and cannot fail.
A guest that must also run on older kernels finds it with `SymLookup` and calls it through the
returned address, treating a missing symbol as false.

## Graphics V2 machines (interim)

[Kernel ABI v9](kernel-v9.md) replaces this section for V2 machines once it is implemented.

A V2 machine ([peripherals v14](../devices/mmio-v14.md#device-selection)) retires the Blitter,
queue, scene and buffered-raster registers that the graphics calls of
[kernel v6](kernel-v6.md#lending-the-screen) write. Until a kernel ABI specifies screen lending
on V2, the kernel reads SYSTEM_FEATURES bit 3 at boot, behind the sequencer probe, as LIBGFX does,
and on a V2 machine:

- **Every stop** (a claim's end, a borrow, a borrower's return, a hold and a resume) writes
  GRAPHICS_RELEASE and no Blitter or queue register. GRAPHICS_RELEASE sets STOP, clears ONCE,
  discards a commit that has not started and aborts an open upload. A release toward a display
  still writes the glyph plane off, the reset region table and the seven display registers. A
  borrower's start writes no `BLIT_MODE`.
- **`BlitWait`** returns 0 at once and reads no register.
- **The hold key** holds the borrower's tasks and then takes the path of a save that does not
  fit: the borrower ends and the lender gets the screen back with a returned event that carries
  the no-space flag. No hold is kept, so `GraphicsResume` returns -4.

A V1 machine is unchanged.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
