<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel ABI v4

The [native v6 kernel](packed-native-v6.md) keeps the v4 exports and task context
introduced with native v5.1. Build `build/kernel.c32n` for the bootable image and
`build/kernel.o` for host debugger symbols. Existing export shim addresses, the
info-block version and the task-table format remain stable.
[Kernel ABI v3](kernel-v3.md) · [Kernel info block](kernel-v2.md#info-block)

Its successor, [kernel ABI v5](kernel-v5.md), adds virtual consoles.

The kernel saves and restores count, first address, kind, strict control and the saved clock
high word alongside each task's stack and pair context. It restores count before first address
and kind. New tasks, including reused slots, begin with empty fault and clock state and flagged
accesses. Boot and idle begin strict. The latest transaction reply is transient. It can change
during kernel code and is outside the saved context.

## Exports

| Export | Result |
| --- | --- |
| `I32 DeviceFaultStrict(U32 strict)` | Select 0 flagged or 1 strict for the calling task. Return the previous bit or -4 on invalid input. |
| `I32 TrapGuardDevice(KDeviceTrapGuard *guard)` | Arm one strict device refusal recovery on the calling task. |
| `I32 TrapTakeV2(KTrapResultV2 *out)` | Copy and consume the current task's unread trap result, including its exact refusal cause. |

These three exports follow `ProgramLock` and `ProgramUnlock`, the last shared v3 exports,
in the order shown. Their prototypes in `<kernel.h>` are available to v6 programs. Both trap
calls check the caller's loaded program and the full aligned input or output buffer. An accepted existing
guard or unread result makes a new arm return -6. With a valid output and no unread result,
either copy returns -1. A rejected call leaves the output and guard state unchanged.
`TrapGuard(NULL)` disarms either guard without consuming a result.

## Strict device leaf

`KDeviceTrapGuard` contains three words in order, `pc`, `recovery_entry` and `fault_address`.
The PC is the exact `LOAD` or `STORE` opcode in the owner program's loaded text. It must be
preceded by `LIT fault_address` and followed by `RET` or `LEAVE; RET` in that same text.
The expected fault address must be an aligned word in the peripheral or graphics window.
The recovery address must also identify a packed instruction start in the owner program's text.
A compiled leaf with stack-resident locals, such as any parameter
([ADR 0034](../../docs/adr/0034-stack-resident-locals.md)), drops them after the access, so its
registration fails closed with `KERR_INVALID`. A leaf without parameters or locals, or one
compiled with `--no-stack-locals`, qualifies.
Registration does not probe the device. Other instructions, including halfword and block
operations, cannot register for reason 14 through either guard API.

Recovery requires the exact registered instruction, address and access direction. The kernel
checks the leaf again at delivery, then applies the v3 one-shot, scheduling, lock and stack
requirements. An ordinary bus ERROR is fatal even when a device guard is armed. A recovered
task retains its fault and clock state and reenters on the fresh stacks described by v3.

`KTrapResultV2` is eight words. The first seven are the v3 `KTrapResult`; word seven
contains the refusal code with bit 8 set on a write, or zero for other reasons.
Either copy API consumes the same pending record. `TrapTake` copies just the v3 prefix.

## Crash record version 2

The 32-word crash record prefix keeps its layout and sequence publication rule. The
kernel writes value 2 to info word 14 at byte offset 56. A legacy kernel leaves that word
zero, or uses the original v1 info block. With value 2, crash word 32 is the refusal cause
in the same format as `KTrapResultV2`. It is zero for every reason except 14. It is written
before the sequence word. An old reader can still decode the first 32 words of the record.

MCP `crash_report` includes the extended record version and numeric cause in a kernel v4 crash
and decodes the name for a refusal. It reports the saved record, which survives later device
activity and unrelated changes to the CPU's context registers.

## Idle task

The packed kernel yields once to dispatch the initial runnable task. When its idle task
resumes, it loops on [WAITIRQ](../microarchitecture/interrupt-wait.md). Its normal interrupt
handler wakes tasks and schedules any ready task that outranks idle.

## Clock and device wait exports

The following calls are appended after `TrapTakeV2`. The clock runs at 16 MHz on the reference
machine and counts CPU edges since reset. The calls preserve the caller's captured high latch,
including when an interrupt runs between a guest's `RDCTX 15` and `RDCTX 16`.

| Export | Result |
| --- | --- |
| `U32 TimeEdges(void)` | Sample the low clock word. |
| `I32 TimeEdges64(U32 *hi, U32 *lo)` | Return 0 and write both words of one sample. Null, unaligned, aliased or out-of-RAM words return -4 and write nothing. |
| `I32 SleepEdges(U32 edges)` | Return 0 after at least the requested relative delay. Zero returns immediately and values above `0x7fffffff` return -4. |
| `I32 SleepUntil(U32 deadline)` | Return 0 once the clock reaches the absolute low word. Zero distance and past deadlines return immediately. A distance of `0x80000000` is ambiguous and returns -4. |
| `U32 WaitFrame(void)` | Return the observed frame counter after it differs from the call's initial sample. |
| `I32 SoundWait(U32 mask)` | Return and clear the matching channel-end bits. A zero mask, a bit above channel seven or a selected lane with its end IRQ disabled returns -4. A task without the sound claim returns -6. |

The sleep calls measure distance from the locked clock sample. They lift accepted deadlines
to two words with carry, so a nearby deadline still works across a low-word wrap. Open deadlines
are within half a 64-bit cycle of each other and equal deadlines queue in arrival order.
A waiting task runs when admitted by the existing scheduler and priorities. Timer 0 keeps its
10 ms tick, time slice, `TimeMs` and `TaskSleep` behavior.

### Timer 1

The v5.1 kernel reserves Timer 1. It disables the timer and separately acknowledges source 1
when the alarm-list head changes or an alarm interrupt runs. It wakes due tasks under the lock
and programs the remaining head. An empty list leaves the timer disabled. Task retirement
unlinks its wait and reprograms Timer 1 if the task was the head.

The call into the RAM arming routine establishes the packed fetch phase before
the sample. On the far path the ordinary routine accepts the period store 20 edges after the
sample from the even entry slot (address bit 1 clear) and 21 from the odd slot. A build with
`--frames` takes 21 and 20 edges respectively. The routine uses `__CONS32_FRAMES__` to reverse
the slot correction before the sample in that build. It subtracts 19 or 20 from
`deadline - sample`, because the accepting edge also decrements the counter. The
counts were remeasured when the routine's locals moved onto the data stack
([ADR 0034](../../docs/adr/0034-stack-resident-locals.md)); they were 33 from either
slot, and before the compiler's peephole bundle 35 and 37. The near path writes
period one.
In either path the IRQ handler checks the two-word time under the lock before
marking a task ready. If the trigger falls before the deadline, the handler
re-arms the alarm. An alarm already due at the locked queue check becomes
ready directly. [Packed timing contract](packed-native-v6.md#kernel-shims-and-audited-leaves)

### Interrupt and wait ordering

The handler samples `PENDING & ENABLE` and services input, Timer 0, Timer 1, frame and sound
before choosing the next task. It acknowledges only the recognized enabled sources observed.
In particular, a masked source keeps its pending bit. A higher-priority waiter can preempt
the running task after the handler has processed the other sources in that sample.

For frame events the handler acknowledges the controller before reading FRAME. It wakes each
waiter with an older sample. An event raised on the acknowledgement edge sets the pending
bit again, and a repeated interrupt without a changed counter leaves the new wait queued.

`SoundWait` consumes matching STATUS bits already set before sleeping and leaves the controller
pending bit for the handler. The handler acknowledges source 5, reads STATUS and then writes
only the matching bits back as write-one-to-clear. With no waiter it does not clear STATUS.
Unrelated bits stay available for later calls. A same-channel event between the STATUS sample
and its write-one-to-clear may coalesce with the old bit. An event on the clear edge occurs
after the write, sets the bit and may interrupt again.

Task kill or fatal termination removes wait links before releasing the task slot or its sound
claim. Wait queues and Timer 1 state are represented by normal guest RAM and device state,
so a whole-machine snapshot with a pending alarm replays the same wake and device output.

### Reference fixture

`make test-kernel-timing` boots the linked v6 kernel and observes the Timer 1
bus write and pending edge across low-word wrap. The two linked entry
alignments were exercised independently. The period-one writes were accepted
31 edges after their samples at a lower-slot entry and 33 at an upper-slot
entry. The idle waiter sampled time about 3,100 edges after exact expiry in
both runs. Runnable latency depends on the interrupted instruction, kernel
work and competing priorities.

The same fixture confirms FIFO ties, head removal, masked pending state and snapshot replay
with three pending alarms. It compares the replayed CPU state, device state, guest outputs
and nonzero PCM. A second guest run drives a real video or sound device tick on an IRQ ACK edge
and a sound event on a STATUS clear edge to verify that those bits can reassert.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
