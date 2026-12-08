<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel interface v3 proposal for Phase 5e

Use the kernel v2 page layout and M2 program ownership delivered by ADR 0016. Preserve
existing shims and their call semantics. Append the exports below in table order to the delivered
kernel's existing exports, after `DiskRead`. The [program lock](kernel-v2.md#program-lock)'s
`ProgramLock` and `ProgramUnlock` follow them. This interface revision leaves the binary info-block, task-table and
crash-record layouts unchanged. Host tools continue to identify the info-block schema by its
own version. This proposal relies on the v5 native context semantics.
[Kernel interface v2](kernel-v2.md) · [Native ISA v5](../isa/native-v5.md) · [ADR 0018](../../docs/adr/0018-lisp-world.md)

## Page and pair services

| Signature | Effect |
| --- | --- |
| `U32 PagesTakeCode(U32 pages)` | Take a low-end page run owned by the calling program |
| `I32 PairArenaConfigure(U32 base)` | Bind or clear the task's managed pair arena |
| `I32 TrapGuard(KTrapGuard *guard)` | Arm the current task's one-shot native recovery, or disarm it with NULL |
| `I32 TrapTake(KTrapResult *out)` | Copy and consume the task's pending recovered-trap record |

The [kernel v2 calling-program rule](kernel-v2.md#page-runs) resolves the allocation owner from
the call's return address, falling back to the executing task's owner for code outside a loaded
program block. `PagesTakeCode` uses this rule and shares the run limit, zero failure result,
page alignment, `PagesGive` and owner cleanup rules of `PagesTake`. It takes the lowest matching
run and records it as code in memory accounting. Programs may manage smaller blocks within it
and must keep referenced code allocated. The page kind controls placement and accounting on a
machine without execute protection.

`PairArenaConfigure` operates on the executing task, and the calling program must be that
task's owner. A call through another program's export cannot bind that program's storage to
the task. Base 0 clears this task's binding and installs the reset tuple. A nonzero base must
name the start of a complete data run taken by the calling program with `PagesTake`. First-heap,
argument, code and deferred-file-held runs are invalid. On success take the limit from the
run length, install `(base, limit, limit)` and remember the binding for task context switches.
Return 0 on success, -4 on invalid input, or -6 if the task already binds a different run. A
failed request changes no state. New and ordinary tasks start with an empty tuple. A native
v5 context switch saves and restores it along with the existing context state.

The kernel checks and updates bindings and run ownership under its lock. `PagesGive` follows
the existing bad-run policy if any task still binds the run, including another thread of the
calling program. Task teardown clears that task's binding and context before any affected run
can be reused. Program teardown retires all of its threads' bindings before reclaiming runs,
except for a thread retained inside a file call. M2's deferred holder keeps the program's code
block and runs, including dynamic code and any bound pair run, until the file call finishes
and that thread ends. The holder's retained runs remain unavailable to `PagesGive`. Its binding
and context are retired before the retained pages return to the pool.

## Trap guard

`KTrapGuard` is three aligned u32 words in this order.

| Word | Field |
| --- | --- |
| 0 | Exact PC of the allowed trapping opcode |
| 1 | Address of the task's recovery entry |
| 2 | Reason mask, bit `r` for reason `r` |

`TrapGuard` copies the descriptor under the kernel lock. The calling program must be the
executing task's owner and must have a loaded program. Otherwise it returns -4, including for
a NULL request. The buffer must pass normal RAM validation. Both PC fields must be nonzero,
word aligned and in the task owner's loaded `.text`. The mask must contain at least one of
reasons 5, 6, 7 and 9 and no other bits. The kernel keeps these text bounds through task
teardown. An invalid buffer, PC or mask returns -4. An attempt to arm over a live guard or
unread recovery record returns -6. Success returns 0. NULL disarms this task's guard without
consuming a pending record. The runtime arms only audited leaves whose allowed fault leaves
the world at a published logical safe point. The runtime disarms a successful leaf before
performing unrelated work.

The handler checks the guard's task identity, exact reported PC and reason, saved IE set, and
an ordinary unlocked running task with no scheduler switch or guarded kernel work in progress.
The saved stack bounds must match the running task's assigned slots, with aligned stack
pointers in range and a frame pointer within the live return stack. The handler consumes a
matching guard before transferring control. It copies the delivered fields into that task's
private recovery record, clears the global trap frame STATUS, and starts the
registered entry in the same task's existing stack slots using a fresh context. The entry gets
normal interrupt state, no arguments, an empty logical native data stack, and the task's pair
tuple. It never returns as a C function. Reentry neither resumes the faulting opcode nor keeps
the native frames. The recovery code uses heap-held Lisp frames and pre-published roots.

Unmatched faults take the prior handler path, including any OS debugger routing. A guard does
not recover faults from a kernel caller, interrupts, trap delivery, or a fault with an
untrustworthy machine context. Fatal crash reporting remains compatible with the existing
debugger. Guard and record state are cleared on task release and slot reuse.

`KTrapResult` is seven aligned u32 words in order `reason`, `pc`, `npc`, `fault_address`, `dsp`,
`rsp`, `fp`. Stack addresses describe the abandoned context and are diagnostic only. `TrapTake`
uses the same calling-program check as `TrapGuard`. It returns 0 and consumes this task's record
on a successful copy, -1 when no record is pending or -4 for an invalid caller or output range.
A failed call writes nothing and consumes nothing. Recovery is visible through Lisp debugger
output, while the last fatal crash record remains available through `crash_report`.

## Disk

[`DiskRead`](kernel-v2.md#disk) is as in v2, on a [FAT v3](../disk/fat-v3.md) disk: it reads sectors 0 to SECTORS − 1, where SECTORS is the medium's sector count from the device register of [peripherals v9](../devices/mmio-v9.md), the unused sectors at the top included, and returns -4 (`KERR_INVALID`) for a sector of SECTORS or more. On the 32 MiB medium that is 0–65,535. The kernel mounts only a FAT v3 disk whose boot block geometry passes the [checks of FAT v3](../disk/fat-v3.md#geometry) against SECTORS, and takes every region from the boot block. A mount refused for its geometry fails with -8 and prints `disk: not mounted, error -8: FIELD`, naming the field; one refused for its magic or version prints `disk: not mounted, error -8` as before. Every file call keeps its v2 contract on a mounted disk.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
