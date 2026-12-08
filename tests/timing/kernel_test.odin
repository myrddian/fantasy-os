/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package timing

import "core:encoding/endian"
import "core:log"
import "core:testing"

import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

IMAGE :: #load("../../build/kernel-timing-test.c32n", []byte)
// The same kernel with timer_arm entered from the other fetch slot (tests/kernel/timing_upper).
UPPER_IMAGE :: #load("../../build/kernel-timing-upper-test.c32n", []byte)
FRAMED_IMAGE :: #load("../../build/kernel-timing-framed-test.c32n", []byte)
FRAMED_UPPER_IMAGE :: #load("../../build/kernel-timing-framed-upper-test.c32n", []byte)
TIMER1_PERIOD :: 0xf0052010
IRQ_ACK :: 0xf005a008
SOUND_STATUS :: 0xf005b00c
VIDEO_FRAME :: 0xf005c008
CLOCK_SAMPLE :: 0x40000207FA104000
MARKER :: 0x41563035
PASS :: 0x600d
RESULT :: 0x1100

Arm :: struct {
	sample, commit, request_sample: u64,
	period:         u32,
}

Trace :: struct {
	arms:                              [16]Arm,
	count:                             int,
	samples:                           [3]u64,
	expiry:                            u64,
	frame_ack, sound_ack, sound_read:  bool,
	idle_parked:                       bool,
	frame_sequences, sound_sequences: int,
}

trace: Trace

word :: proc(system: ^machine.Machine, index: int) -> u32 {
	value, _ := endian.get_u32(system.ram[RESULT + 4 * index:][:4], .Little)
	return value
}

observe_bus :: proc(edge: machine.Bus_Edge) {
	if !edge.ready || edge.failed {
		return
	}
	if edge.request.command == .Write {
		switch edge.request.address {
		case TIMER1_PERIOD:
			if edge.request.data != 0 && trace.count < len(trace.arms) {
				trace.arms[trace.count] = {trace.samples[0], edge.clock, trace.samples[2], edge.request.data}
				trace.count += 1
			}
		case IRQ_ACK:
			if edge.request.data & (1 << 6) != 0 {
				trace.frame_ack = true
			}
			if edge.request.data & (1 << 5) != 0 {
				trace.sound_ack = true
				trace.sound_read = false
			}
		case SOUND_STATUS:
			if trace.sound_ack && trace.sound_read {
				trace.sound_sequences += 1
			}
			trace.sound_ack = false
		}
	} else if edge.request.command == .Read {
		if edge.request.address == VIDEO_FRAME && trace.frame_ack {
			trace.frame_sequences += 1
			trace.frame_ack = false
		}
		if edge.request.address == SOUND_STATUS && trace.sound_ack {
			trace.sound_read = true
		}
	}
}

step :: proc(system: ^machine.Machine) -> machine.State {
	before := cpu.cons32_cpu_observe(system.cpu_state, .Instruction)
	edge := machine.step_micro(system, 1, observe_bus)
	if edge.state.phase == .Interrupt_Wait {
		trace.idle_parked = true
	}
	if before == CLOCK_SAMPLE && edge.retired != 0 {
		trace.samples[2], trace.samples[1], trace.samples[0] =
			trace.samples[1], trace.samples[0], edge.state.clocks - 1
	}
	if trace.count > 0 && trace.expiry == 0 &&
	   machine.read_register(system, machine.IRQ_PENDING_INDEX) & 2 != 0 {
		trace.expiry = edge.state.clocks
	}
	return edge.state
}

boot :: proc(system: ^machine.Machine, image := IMAGE) -> bool {
	if !machine.load_native(system, image) {
		return false
	}
	// The mailbox becomes ready after the embedded kernel is validated and relocated.
	for _ in 0..<16_384 {
		machine.run_clocks(system, machine.MAX_CLOCKS)
		if value, ready := machine.receive_mail(system); ready {
			return value == MARKER
		}
	}
	return false
}

snapshot_alarms :: proc(
	system: ^machine.Machine,
	fork: ^machine.Machine,
	snap: []byte,
) -> bool {
	for _ in 0..<500_000 {
		edge := step(system)
		if edge.phase == .Faulted || edge.phase == .Halted {
			log.infof("setup stopped %v TOS %d periods %v", edge.phase, edge.native.tos, trace.arms[:trace.count])
			return false
		}
		if trace.count == 5 {
			// First far and near waits, cancelled head, tied head, then earlier third waiter.
			saved := machine.save_snapshot(system, snap)
			restored := saved && machine.restore_snapshot(fork, snap)
			log.infof("three pending alarms saved and restored: %v", restored)
			return restored
		}
	}
	log.infof("checkpoint budget hit, %v", trace.arms[:trace.count])
	return false
}

verify_replay :: proc(t: ^testing.T, system, fork: ^machine.Machine, expected: machine.State) {
	actual, stop := machine.run_until(fork, 2_000_000)
	testing.expect_value(t, stop, machine.Stop_Reason.Halted)
	testing.expect_value(t, actual.state, expected)
	testing.expect_value(t, machine.inspect_io(fork), machine.inspect_io(system))
	for i in 0..<14 {
		testing.expect_value(t, word(fork, i), word(system, i))
	}
	want, got: [8_192]i16
	n := machine.read_audio(system, want[:])
	m := machine.read_audio(fork, got[:])
	testing.expect_value(t, n, m)
	testing.expect(t, n > 0)
	testing.expect(t, want == got)
	nonzero := false
	for sample in want[:2*n] {
		nonzero = nonzero || sample != 0
	}
	testing.expect(t, nonzero)
}

verify_edges :: proc(t: ^testing.T, system: ^machine.Machine) -> (far_edges: u64) {
	if !testing.expect(t, trace.count >= 2) {
		return
	}
	first, near := trace.arms[0], trace.arms[1]
	target := u64(word(system, 1)) << 32 | u64(word(system, 0))
	wake := u64(word(system, 3)) << 32 | u64(word(system, 2))
	log.infof("first sample %d commit %d period %d expiry %d target %d wake %d", first.sample,
	          first.commit, first.period, trace.expiry, target, wake)
	log.infof("near sample %d commit %d period %d return %d expiry lateness %d; masked wake %d after release %d",
	          near.sample, near.commit, near.period, word(system, 5) - word(system, 4),
	          near.commit - (near.request_sample + 460),
	          word(system, 8) - word(system, 6), word(system, 8) - word(system, 7))
	far_edges = first.commit - first.sample
	testing.expect(t, far_edges == FAR_EDGES_MIN || far_edges == FAR_EDGES_MIN + 1)
	for arm in trace.arms[:trace.count] {
		if arm.period > 1 {
			testing.expect_value(t, arm.commit - arm.sample, far_edges)
		}
	}
	testing.expect_value(t, first.commit + u64(first.period) - 1, target)
	testing.expect_value(t, trace.expiry, target)
	testing.expect_value(t, first.sample >> 32, 7)
	testing.expect_value(t, target >> 32, 8)
	testing.expect(t, wake >= target && wake - target < 6_000)
	testing.expect_value(t, near.period, 1)
	testing.expect_value(t, near.commit - near.sample, NEAR_EDGES)
	near_deadline := near.request_sample + 460
	testing.expect(t, near.commit >= near_deadline && near.commit - near_deadline < 100)
	testing.expect(t, trace.frame_sequences > 0 && trace.sound_sequences >= 2)
	testing.expect(t, trace.idle_parked, "the real kernel parked its idle task")
	return
}

// The two fetch slots take 20 and 21 edges on the far path. A physical frame reverses
// which entry slot gives each count. Both prologues take 22 edges on the near path.
FAR_EDGES_MIN :: 20
NEAR_EDGES :: 22

@(test)
kernel_alarms_wrap_waits_and_replay :: proc(t: ^testing.T) {
	verify_timer_slots(t, IMAGE, UPPER_IMAGE)
	verify_timer_slots(t, FRAMED_IMAGE, FRAMED_UPPER_IMAGE)
}

verify_timer_slots :: proc(t: ^testing.T, image, upper_image: []byte) {
	ordinary := alarms_wrap_waits_and_replay(t, image)
	padded := alarms_wrap_waits_and_replay(t, upper_image)
	testing.expect(t, ordinary != padded, "the two kernels put timer_arm in different fetch slots")
}

alarms_wrap_waits_and_replay :: proc(t: ^testing.T, image: []byte) -> (far_edges: u64) {
	system, fork: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !testing.expect(t, machine.init(&fork)) {
		return
	}
	defer machine.destroy(&fork)

	trace = {}
	snap := make([]byte, machine.SNAPSHOT_SIZE)
	defer delete(snap)
	if !testing.expect(t, boot(&system, image) && machine.save_snapshot(&system, snap)) {
		return
	}
	clock_offset :: machine.SNAPSHOT_CPU_START + 8 * 9
	endian.put_u64(snap[clock_offset:][:8], .Little, 0x00000007ffffe000)
	if !testing.expect(t, machine.restore_snapshot(&system, snap) && machine.send_mail(&system, 1)) {
		return
	}
	drained: [8_192]i16
	machine.read_audio(&system, drained[:])
	if !testing.expect(t, snapshot_alarms(&system, &fork, snap)) {
		return
	}

	state: machine.State
	for _ in 0..<2_000_000 {
		state = step(&system)
		if state.phase == .Faulted || state.phase == .Halted {
			break
		}
	}
	if testing.expect_value(t, state.phase, cpu.Phase.Halted) {
		testing.expect_value(t, state.native.tos, PASS)
		far_edges = verify_edges(t, &system)
		verify_replay(t, &system, &fork, state)
	}
	return
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
