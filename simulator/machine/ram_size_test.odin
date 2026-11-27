package machine

import "core:strings"
import "core:testing"
import cpu "cons32:simulator/bindings"

// RAM size at run time (bus memory v4, peripherals v5) and snapshot v8.

@(private = "file")
MIB_32 :: 0x02000000

@(private = "file")
RAM_SIZE_REGISTER :: 0xF005D000

// Runs a v2 builder on a fresh machine of ram_bytes and returns the final state.
@(private = "file")
run_sized :: proc(t: ^testing.T, builder: ^Builder, ram_bytes: u32, loc := #caller_location) -> State {
	system: Machine
	if !testing.expect(t, init(&system, ram_bytes = ram_bytes), loc = loc) {
		return {}
	}
	defer destroy(&system)
	builder.version = 2
	return run_native(t, &system, finish(builder))
}

// Loads the word at address and halts.
@(private = "file")
load_at :: proc(t: ^testing.T, address, ram_bytes: u32, loc := #caller_location) -> State {
	b: Builder
	lit(&b, address)
	op(&b, .LOAD, .HALT)
	return run_sized(t, &b, ram_bytes, loc)
}

@(private = "file")
expect_memory_error :: proc(t: ^testing.T, state: State, loc := #caller_location) {
	testing.expect_value(t, state.phase, cpu.Phase.Faulted, loc)
	testing.expect_value(t, state.fault, cpu.Fault.Memory_Error, loc)
}

@(test)
ram_size_register_reports_the_machine_size :: proc(t: ^testing.T) {
	state := load_at(t, RAM_SIZE_REGISTER, MIB_32)
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect_value(t, state.native.tos, MIB_32)
	state = load_at(t, RAM_SIZE_REGISTER, cpu.RAM_BYTES)
	testing.expect_value(t, state.native.tos, cpu.RAM_BYTES)

	write: Builder
	lit(&write, 0)
	lit(&write, RAM_SIZE_REGISTER)
	op(&write, .STORE, .HALT)
	expect_memory_error(t, run_sized(t, &write, MIB_32))
	expect_memory_error(t, load_at(t, RAM_SIZE_REGISTER + 4, MIB_32))

	// STOREB writes one lane. LOADB reads the whole word (native v2), so its lane rule is only
	// visible on the bus, which tests/components/cpu_memory_test.c checks.
	byte_write: Builder
	lit(&byte_write, 0)
	lit(&byte_write, RAM_SIZE_REGISTER)
	op(&byte_write, .STOREB, .HALT)
	expect_memory_error(t, run_sized(t, &byte_write, MIB_32))
}

@(test)
ram_ends_at_the_machine_size :: proc(t: ^testing.T) {
	state := load_at(t, MIB_32 - 4, MIB_32)
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	expect_memory_error(t, load_at(t, MIB_32, MIB_32))
	expect_memory_error(t, load_at(t, 0x01000000, cpu.RAM_BYTES))
}

@(test)
init_rejects_bad_ram_sizes :: proc(t: ^testing.T) {
	for size in ([?]u32{0, 0x00F00000, 0x01080000, 0x10100000}) {
		system: Machine
		testing.expectf(t, !init(&system, ram_bytes = size), "size %08X accepted", size)
	}
	system: Machine
	if testing.expect(t, init(&system, ram_bytes = cpu.RAM_MAX_BYTES)) {
		testing.expect_value(t, len(system.ram), int(cpu.RAM_MAX_BYTES))
		testing.expect_value(t, system.ram_bytes, cpu.RAM_MAX_BYTES)
		destroy(&system)
	}
}

@(test)
debug_access_follows_the_machine_size :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system, ram_bytes = MIB_32)) {
		return
	}
	defer destroy(&system)
	testing.expect_value(t, write_memory(&system, MIB_32 - 4, {7}, 4), Debug_Error.None)
	words, error := read_memory(&system, MIB_32 - 4, 1, 4)
	defer delete(words)
	testing.expect(t, error == .None && words[0] == 7)
	_, error = read_memory(&system, MIB_32, 1, 1)
	testing.expect_value(t, error, Debug_Error.Out_Of_Range)
}

@(test)
parse_ram_mib_bounds :: proc(t: ^testing.T) {
	for arg in ([?]string{"15", "257", "17.5", "", "0", "-16", "032x", "4294967312"}) {
		_, ok := parse_ram_mib(arg)
		testing.expectf(t, !ok, "%q accepted", arg)
	}
	bytes, ok := parse_ram_mib("32")
	testing.expect(t, ok && bytes == MIB_32)
	bytes, ok = parse_ram_mib("16")
	testing.expect(t, ok && bytes == cpu.RAM_BYTES)
	bytes, ok = parse_ram_mib("256")
	testing.expect(t, ok && bytes == cpu.RAM_MAX_BYTES)
}

@(test)
snapshot_v8_round_trips_at_32_mib :: proc(t: ^testing.T) {
	system, fork, small: Machine
	if !testing.expect(t, init(&system, ram_bytes = MIB_32)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork, ram_bytes = MIB_32)) {
		return
	}
	defer destroy(&fork)
	if !testing.expect(t, init(&small)) {
		return
	}
	defer destroy(&small)
	testing.expect_value(t, write_memory(&system, MIB_32 - 4, {0xA5A5A5A5}, 4), Debug_Error.None)

	snapshot := make([]byte, snapshot_size(&system))
	defer delete(snapshot)
	testing.expect_value(t, len(snapshot), 12_735_628 + MIB_32)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect_value(t, string(snapshot[:12]), "C32S\x08\x00\x00\x00\x00\x00\x00\x02")
	testing.expect(t, restore_snapshot(&fork, snapshot))
	testing.expect(t, inspect(&fork) == inspect(&system))
	expect_ram(t, &fork, MIB_32 - 4, {0xA5A5A5A5})

	before := inspect(&small)
	testing.expect(t, !restore_snapshot(&small, snapshot))
	testing.expect(t, inspect(&small) == before)
	message := snapshot_ram_mismatch(&small, snapshot[:12])
	testing.expectf(t, strings.contains(message, "33554432") && strings.contains(message, "16777216"),
	                "message %q", message)
	testing.expect_value(t, snapshot_ram_mismatch(&fork, snapshot[:12]), "")

	// Device word 24 must equal the header's size, even when it holds another valid size.
	ram_word := len(snapshot) - cpu.DEVICE_BYTES + cpu.REGISTER_OFFSET + 4 * 24
	copy(snapshot[ram_word:], "\x00\x00\x00\x01")
	before = inspect(&fork)
	testing.expect(t, !restore_snapshot(&fork, snapshot))
	testing.expect(t, inspect(&fork) == before)
	copy(snapshot[ram_word:], "\x00\x00\x00\x02")
	testing.expect(t, restore_snapshot(&fork, snapshot))
}

// A v7 file, the v8 layout without the RAM-size word, restores at 16 MiB and only there.
@(test)
snapshot_v7_restores_at_16_mib :: proc(t: ^testing.T) {
	system, fork, large: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	if !testing.expect(t, init(&large, ram_bytes = MIB_32)) {
		return
	}
	defer destroy(&large)
	testing.expect_value(t, write_memory(&system, 0x00FFFFFC, {0x5A5A5A5A}, 4), Debug_Error.None)
	_, _ = run_clocks(&system, 5)

	current := make([]byte, snapshot_size(&system))
	defer delete(current)
	testing.expect_value(t, len(current), 29_512_844)
	testing.expect(t, save_snapshot(&system, current))
	legacy := make([]byte, len(current) - 4)
	defer delete(legacy)
	copy(legacy, "C32S\x07\x00\x00\x00")
	copy(legacy[8:], current[12:])
	// The v7 device payload holds zero where v8 holds the RAM size.
	ram_word := len(legacy) - cpu.DEVICE_BYTES + cpu.REGISTER_OFFSET + 4 * 24
	copy(legacy[ram_word:], "\x00\x00\x00\x00")
	testing.expect_value(t, len(legacy), 29_512_840)

	testing.expect(t, restore_snapshot(&fork, legacy))
	testing.expect(t, inspect(&fork) == inspect(&system))
	expect_ram(t, &fork, 0x00FFFFFC, {0x5A5A5A5A})
	testing.expect_value(t, string(fork.devices[cpu.REGISTER_OFFSET + 4 * 24:][:4]), "\x00\x00\x00\x01")
	testing.expect_value(t, string(legacy[ram_word:][:4]), "\x00\x00\x00\x00")

	testing.expect(t, !restore_snapshot(&large, legacy))
	message := snapshot_ram_mismatch(&large, legacy[:12])
	testing.expectf(t, strings.contains(message, "16777216") && strings.contains(message, "33554432"),
	                "message %q", message)
}
