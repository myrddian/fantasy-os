<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Phase 5e Lisp world

- **Status** Proposed
- **Decision** [ADR 0018](../../adr/0018-lisp-world.md)

## Delivery boundary

Phase 5e boots a Lisp world to the text console. A person at the desktop or an MCP client can
evaluate forms, compile and redefine functions while another Lisp process runs, use restarts,
and boot saved definitions and data. The Lisp compiler and the ordinary interactive world are
guest Lisp. A small C core supplies boot, reading, printing, interpretation during bootstrap,
allocation, collection and native-call support. This amends the languages-by-layer decision in
[ADR 0011](../../adr/0011-phase5c-kernel.md). The application language and tag-based safety follow
[ADR 0010](../../adr/0010-phase5a-platform-and-compiler.md).

The GUI environment, game API, asset editors and HolyC32 interoperability follow later. The
text session uses kernel calls through shims. Typed runtime bridges can later reach those APIs
and the graphics device. ADR 0017 already supplies Copper and Blitter on main. A graphical
session will draw its own text at 1024 × 768 and can use ADR 0013 for scene presentation. The
future pro session can run HolyC32 tasks alongside the Lisp world through the same scheduler.

## Integration baseline

The OS rework landed on GitHub `main` at `0dd2e77` in PR #14. System utilities remains ADR 0015.
ADR 0016 delivers kernel interface v2, native ISA v4, C32N v4 and the dynamic RAM-size layout.
FAT v2 and `/SYS/BOOT.CFG` are present. The kernel exports `PagesTake`, `PagesGive`,
`FileReadAt`, `FileRename`, `TaskRunWith` and console input through shims. Lisp uses the
delivered page pool and kernel ABI. M2 landed at `1b707d3` in PR #15. Its libc is linked
into each program, and a page call's return address determines which loaded program owns the
run. Calls from outside a loaded program use the running task's owner.
[OS rework PR](https://github.com/myrddian/fantasy-os/pull/14) · [M2 PR](https://github.com/myrddian/fantasy-os/pull/15) · [System utilities ADR 0015](../../adr/0015-system-utilities.md) · [Memory layout ADR 0016](../../adr/0016-memory-layout.md)

Native v5 and C32N v5 are the proposed Lisp extension after the layout-only v4. Assembling
the merged v4 produces 370 non-HALT words through micro-address `174` and 89 set
dispatch entries, including context dispatches. The equivalent v3 figures are 365, `16F`, and
89. These counts exclude words that encode the HALT fill value. The limits are 4,096 microwords
and 1,024 dispatch entries. Budget at most 128 additional occupied microwords for the first
extension and record the assembled counts and timing in the implementation. Use the current CPU
v1 datapath, control store and bus. [CPU decision](../../adr/0009-cpu-v1.md)

## Words, storage and allocation

| Low bits | Value | Representation |
| --- | --- | --- |
| `00` | Fixnum | Signed 30-bit value shifted left two bits |
| `01` | Cons | Eight-byte-aligned cell address plus 1. Its two words are `car` and `cdr` |
| `10` | Header object | Eight-byte-aligned object start plus 2 |
| `11` | Immediate | Kind in bits 5:2 and payload in bits 31:6 |

Immediate kinds 0, 1, 2 and 3 are `NIL`, `T`, internal unbound and Unicode character. The first
three require a zero payload. Kind 4 is an internal end-of-input marker with zero payload. Other
encodings are reserved. Scalar characters exclude surrogate code points. `NIL` and `T` have
symbol semantics and live in the user package as constants.

A header object starts with two words. Word 0 has a kind in bits 7:0 and a total length in
32-bit words in bits 31:8, including the two header words and any final zero alignment word.
Word 1 is reserved and zero. Logical lengths and type-specific fields start after the header.
The allocator keeps side metadata for starts, live occupancy, free blocks and tracing. A tag,
an aligned address and a plausible header alone are insufficient to dereference an object.
Runtime accessors check the owning arena and live start before reading a header, then validate
its kind and index against the typed shape. The Lisp compiler uses these rules at the language
boundary. The machine still allows ordinary native code to access unprotected RAM.

Use one contiguous pair run from the pool and managed header arenas in separate runs. The pair
run is fixed for an active world, initially 1 MiB on the reference board, with an explicit
startup size option. The C allocator uses per-cell occupancy and a free list. The kernel installs
`(base, end, end)` as the native pair tuple for that run so raw `CONS` reports exhaustion. Managed
`CONS` allocates and initializes both fields, then publishes the cell. Lisp checks a live cell
before using raw memory or a native `CAR` or `CDR`. Other tasks receive their own pair tuple and
normally keep it empty. The program owns the run and each task keeps its own tuple. Only
code from the task's owning program can bind a run to that task. A run remains reserved as
long as any task has it bound or a deferred kernel file call holds it. Header arenas grow
by page runs and reuse swept blocks through size classes. Size, alignment and allocation
products are checked before use. Keep the allocator, reader, printer, interpreter, tagged
access and tracing in separate small source files.

| Header kind | Payload after the header | Traced fields |
| --- | --- | --- |
| 1 Symbol | name, package ID, value, function, macro, property list, flags | name, value, function, macro, property list |
| 2 String | scalar count, then unsigned Unicode scalars, one per word | none |
| 3 Simple vector | length then tagged elements | elements |
| 4 Byte vector | length then bytes packed little-endian, final unused bytes zero | none |
| 5 Closure | code descriptor, capture count then captured tagged values or cells | descriptor and captures |
| 6 Cell | tagged value | value |
| 7 Struct descriptor | name, slot-name vector and defaults vector | all three values |
| 8 Struct instance | descriptor, field count then tagged fields | descriptor and fields |
| 9 Hash table | test ID, entries and runtime indexing state | tagged keys and values |
| 10 Fixed point | a signed 16.16 word | none |
| 11 Code descriptor | code ID, constants, native entry table and live code ownership | constants and tagged metadata |
| 12–15 Runtime records | condition, logical frame, process and control record, respectively | fields named by their private descriptors |

Zero padding brings lengths to an even word count. Raw native addresses, frame indices, hash
bucket offsets and scalar fields are excluded from tracing. Stable tags, shapes and symbolic
code descriptors make future Lisp-aware debugging possible.

## Collector and a frame budget

Use precise, incremental, nonmoving mark and sweep. Nonmoving objects keep `EQ` identity, native
literal references and debugger addresses stable during a session. The collector divides root
enumeration, mark work and sweeping into the same bounded units. Root stores, object reference
stores and publication of initialized allocations shade the incoming target while marking.
This conservative insertion barrier covers writes to slots already visited and writes beneath
a paused root scan. New objects are born marked during a collection and initialize references
through the barrier. It takes a bounded lookup with metadata allocated in advance and cannot
allocate. An epoch bit makes allocated objects initially white at the next cycle boundary
without a heap-wide clear. Finish root enumeration and exhaust gray work before sweeping.
C temporary references that survive a poll live in explicit shadow roots.

Roots include the intern table, globals, process and frame records, handler and restart records,
active compilation state and code constants held by live descriptors. The mark worklist uses
start-indexed gray bitmaps with bounded-level summary bitmaps. A cursor walks a large vector or
table a field at a time. Native stacks are never scanned conservatively. Sweep walks bounded
metadata positions, rejoins free blocks through bounded size-class operations, and slices
metadata and any zeroing work as well. Queue empty page runs for release outside the collector
slice so kernel page accounting cannot consume its budget. Disk save or cold boot can do
whole-cycle work with the world quiescent.

Initial acceptance target is a collector slice of at most 16,000 guest edges at 16 MHz, with a
starting quota of 32 root slots, field visits or sweep steps per dispatcher round. One virtual
60 Hz frame is 266,666 or 266,667 edges. Instrument exact guest edges for worst cases including
large vectors, gray-work lookup, free-block coalescing, sparse roots and a hot write barrier.
Lower the quota or split any step that exceeds the target. Report allocator or scheduler waiting
separately from collector pause. Allocation debt schedules slices early. An interactive
allocation can report `storage-condition` from preexisting data and leaves eight pair slots
in reserve. It never forces an unbounded full collection.

The LE05 collector uses two root or mark steps per slice and at most one sweep step. The
`LISPGC` guest fixture measures slices with timer 1 and local interrupts disabled only around
the measurement. It observed maximum root, mark and sweep slices of 10,758, 7,915 and 11,458
edges, respectively, and a maximum measured insertion barrier of 5,925 edges. The fixture
scans an 8,192-element vector, changes an already visited reference, recycles a frame during
root scanning and rejoins the largest allocator size class. A separate kernel task observed
110 virtual frames with zero missed frames. The `LISPGCEDGE` guest stresses aligned fresh gray
paths in three distinct arenas. Its maximum root and mark slices were 13,796 and 14,280 edges.
Setup and page-run allocation or release occur outside the measured intervals. The allocator
reports storage pressure without waiting inside an allocation call.

The default pair run is 256 pages. Pass `run lisp --pair-pages N` with 1–1,024 pages to size
it at startup. The collector and reader share the same Lisp world and preserve raw pair
occupancy checks even when collection is pending.

## Native compiler, frames and live processes

The compiler is Lisp. It reads and expands macros, resolves lexical slots and captures, lowers
control transfers to continuation points, and emits CONS-32 native words, constants, typed
relocations and an entry-offset table. Local mutation shared by closures uses cells. A block
returns to a C dispatcher with a defined action such as continue, call, return, yield or unwind.
Each entry accepts three raw pointers using the C convention, to the world, process and current
logical frame, and returns one raw action word. Operands and pending results are already stored
in typed frame slots before a block returns. The dispatcher calls a validated entry through
`CALLI`. Loops, traversals, I/O and compiler passes split long work at explicit safe points.
There is no bytecode dispatch in ordinary compiled `DEFUN` bodies.

Logical Lisp frames are heap records with function, caller, continuation number, tagged slots,
return destination and dynamic-chain marks. Native blocks and C helpers use the two existing
16 KiB kernel stack slots only while they execute. No Lisp recursion accumulates native frames
across calls. Admit a block only with measured headroom for its bounded native frame and helpers,
and reserve at least 2 KiB on each native stack for dispatch, kernel and interrupt entry. If
measurement needs more, increase the reserve or split the helper. Exhausted logical-frame or
native-stack budget signals `storage-condition` at a safe point. Lisp nonlocal control is a
logical-frame operation. Unwind executes each intervening cleanup and removes its dynamic
bindings, handler, catch and restart scopes in outward order.

One Lisp world owns one kernel task. Inside it, a cooperative FIFO scheduler runs lightweight
processes, initially a REPL and background workers. Switching happens only at a safe point.
Each process owns frame roots, dynamic bindings, outstanding multiple values and condition state.
A process waiting for console input polls via kernel availability. When no work is runnable the
world may block for input or sleep to its next timer. It leaves its kernel task preemptible and
shares the machine with ordinary HolyC32 and C tasks. The collector suspends logical mutators for
one slice. Other kernel tasks retain the existing scheduler and preemption rules.

Global calls look up a symbol's current function cell at each invocation. Install a compiled
definition by replacing that cell in one word store after code, descriptors and relocations are
complete. A call site keeps the named lookup even when the first binding is a built-in primitive.
An active frame or captured function object holds its original closure and code.
Named recursive calls still consult the current binding. No Lisp function consumes a kernel
shim. Allocate native code in small sub-blocks within program-owned, low-end page runs, with
nonmoving blocks and per-code-object liveness tied to descriptors and frames. Arena growth and
release pass through the runtime linked into the world, so calls use its loaded program as the
page owner. The runtime releases a run when every sub-block is dead. The kernel allows
ordinary guest data to occupy those pages, since the machine has no execute protection.

## Bootstrap and rebuild

The normal disk build compiles the C core with `cons32cc`, links it with `cons32-ld` and the
program's libc, and places it and ordered Lisp source files on the disk. The existing firmware
and disk tooling may prepare the boot medium. Compiler generation and compilation of Lisp
sources run on CONS-32.

1. `/BIN/LISP` starts the C core. Without a valid saved world it evaluates the ordered compiler
   sources in bootstrap mode. `DEFUN` and `DEFMACRO` can bind interpreted bodies during this
   one seed load. Interpreted and compiled bridge calls share validation and frame roots.
2. The interpreted compiler compiles the same source list into a canonical relocatable compiler
   module B1. Check that all compiler entries now use native code. Run B1 to emit B2. Compare the
   canonical module bytes B1 and B2 on the guest, including fixups, entries, constants and padding.
3. Load the verified compiler and compile the interactive environment with it. Normal `DEFUN`
   and `DEFMACRO` compile before publishing. A failed definition leaves the previous binding.
   Cold bootstrap is the explicit interpreted exception. Restore of a saved world loads its code
   descriptors and fixes up the native modules directly.

The module writer orders definitions by source manifest, emits constants and relocations in
deterministic encounter order, and encodes them without process addresses, clock values or hash
bucket order. Test rebuild at different page placements. A guest can regenerate the compiler
after the original bootstrap source feed is finished. Saving the compiler artifact is distinct
from saving a user world.

## Conditions, interrupts and trap recovery

Ordinary compiled operations check tags, allocation, argument counts, indices, division by zero,
overflow and stack budget before mutation. `(CAR NIL)` returns `NIL`. `(CAR 5)` signals
`type-error`. The REPL installs `use-value` at appropriate recoverable language operations and
`abort` per top-level form, and lists active named restarts for an unhandled error. A debugger
can print the attached logical frame chain while retaining its roots. `handler-bind` runs in the
signalling context, and `handler-case` transfers outward through the same unwinder as restarts.
[Common Lisp CAR and CDR](https://www.lispworks.com/documentation/HyperSpec/Body/f_car_c.htm) · [Common Lisp condition types](https://www.lispworks.com/documentation/HyperSpec/Body/09_aa.htm)

For actual hardware faults, use a per-task one-shot kernel trap guard around a small audited
native leaf with an exact PC and allowed reason. The leaf and recovery entry are in the task
owner's loaded executable text. Outside that leaf, faults follow ordinary kernel handling.
Before arming, publish the Lisp process, logical continuation and root state in the world. The
leaf runs with normal interrupts enabled, no kernel or file lock held and no partially published
mutation. When the global trap handler matches the guard, it clears the delivered frame and
re-enters a fixed runtime recovery entry on fresh stacks in the same task slot. That entry takes
the copied trap, raises a Lisp condition against the saved logical frames and unwinds through
their cleanups. It never resumes the faulting opcode. Explicitly test an actual native divide
trap in this path independently of ordinary checked Lisp arithmetic. A fault in the kernel,
an unaudited address, a damaged runtime or an arbitrary bus error retains fatal handling and
the existing debugger crash record. [Kernel recovery contract](../../../spec/abi/kernel-v3.md)

## World images and verification

Save a logical band on the guest FAT disk. It carries globals, the intern table, typed objects
by ID, compiled module words and fixups, and a symbolic session entry. The world quiesces at
the top-level save boundary. Background processes must stop and close transient resources, then
are started again by the session entry on boot. Live kernel stacks, devices, timers and open
handles belong to the running machine. The band format relocates to different page placements
and preserves shared references and cycles. Build a candidate graph and validate it before
publishing it. Write to the older of two slot files, with generation, size and checksum so an
invalid new slot leaves a usable prior image when the disk still reads it. The band does not
depend on emulator snapshot machinery. [Lisp band v1](../../../spec/lisp/band-v1.md)

Keep the current MCP console and native debugger endpoints. Test the actual shell and REPL
through MCP, check function redefinition while a worker runs, compare guest-produced compiler
artifacts, and test a new boot with a previously written band. Use a file-backed disk session
with explicit disk export for the full power-cycle test. For corruption and ordinary fatal
traps keep `crash_report`, host native stepping, memory, breakpoints and symbols usable.

The implementation plan ends with a documented demo transcript and the full repository suite.
The independent checks use literal tags, image bytes and expected frames, with no host Lisp
reference implementation in the build. [Implementation plan](../plans/2026-11-27-lisp-world.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
