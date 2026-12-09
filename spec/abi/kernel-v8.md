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

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
