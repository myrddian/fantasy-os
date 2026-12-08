<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0020 · Guest graphics and sound libraries

**Status** Proposed.

## Context

CONS-32 programs use shared graphics and sound hardware. Existing examples drive the devices
through registers and kernel ownership calls. LIBGFX and LIBSND provide the reusable operations
needed by C, HolyC32 and the Lisp world. The M2 linker already supports ordinary library objects
and links libc into each program. [ADR 0016](0016-memory-layout.md) · [ELF linking](../../spec/abi/elf-v1.md#ld)

## Decision

- Build `build/libgfx.o` and `build/libsnd.o` from separate guest C objects with `ld --library`.
  Install the same bytes as `/SYS/LIB/LIBGFX.O` and `/SYS/LIB/LIBSND.O`. Publish declarations
  accepted by C and HolyC32. Applications name each library as an ordered input to `ld`. The
  host and guest use identical object bytes and argument ordering. Normal libc selection and
  startup continue to use M2’s existing rules.
- Expose distinct, stable library symbols through the existing C calling convention. Public
  calls use fixed-arity scalar words and pointers, including pointers to caller-owned records
  with documented sizes. The caller retains each buffer until the operation has consumed or
  copied it. Library state belongs to the current device owner. Reclaim library resources at
  shutdown or task exit. Any change to the kernel ownership contract needs its own reviewed
  specification. [C calling convention](../../spec/abi/c-calling-v1.md) · [Kernel ownership](../../spec/abi/kernel-v1.md)
- Share status conventions across both libraries. Calls that report conditions use a signed
  result and documented codes, including an explicit retry outcome when hardware work is still
  in flight. Libraries validate operation arguments and obey device ownership and timing. Batches
  observe the task’s refusal latch without clearing it. Saturation makes a before-and-after count
  inconclusive and must have a defined result in the device API. [Guest device ABI](../../spec/abi/guest-device-v1.md)
- Link both libraries into the Lisp guest program. Bind a fixed symbol table of typed signatures
  through one runtime bridge and the same guest C entry points. Convert Lisp fixnums only within
  their documented ranges. Convert boxed fixed values to signed 16.16 words. Represent wider
  quantities explicitly rather than losing high bits. Treat buffer bounds, alignment and resource
  handles as part of the signature. Borrow only rooted byte storage and only for the duration of
  a synchronous call. Device pending work retains library-owned storage or a checked handle.
- Convert recoverable errors into Lisp conditions at a logical safe point. Integrate long waits
  with the Lisp scheduler so a graphics or sound wait leaves other Lisp processes runnable.
  Live device handles are scoped to the active session. A band may preserve the Lisp description
  of a resource. The restored session must reacquire the device and recreate that resource.

## Acceptance

Link one fixture with each library on the host and in the guest and compare ELF bytes. Exercise the
same exported entry points from C, HolyC32 and Lisp. Verify that rejected lengths, invalid resource
handles and device refusals leave the guest task responsive. The integrated Lisp fixture must
present graphics, play music with an effect and leave the REPL usable while both devices run.
[Implementation plan](../superpowers/plans/2026-11-28-lisp-graphics-sound.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
