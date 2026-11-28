package machine

import "core:encoding/endian"
import "core:fmt"
import cpu "cons32:simulator/bindings"

// Snapshot v11 (spec/snapshots/format-v11.md): the header, the RAM size word, the CPU block v4 of
// v10, then RAM of that size, ROM and the device payload with its 32 MiB medium. Restore accepts
// only v11.
SNAPSHOT_HEADER :: "C32S\x0b\x00\x00\x00"
NATIVE_VERSION_PROFILE_V5_1 :: 0x105
SNAPSHOT_CPU_PROFILE_WORD :: 41
SNAPSHOT_CPU_START :: len(SNAPSHOT_HEADER) + 4
SNAPSHOT_CPU_END :: SNAPSHOT_CPU_START + 8 * cpu.CPU_SNAPSHOT_WORDS
// The end of RAM, the end of ROM and the size of a v11 snapshot of a machine with the default
// 16 MiB of RAM. snapshot_size gives the size for any machine.
SNAPSHOT_RAM_END :: SNAPSHOT_CPU_END + cpu.RAM_BYTES
SNAPSHOT_ROM_END :: SNAPSHOT_RAM_END + cpu.ROM_BYTES
SNAPSHOT_SIZE :: SNAPSHOT_ROM_END + cpu.DEVICE_BYTES
// The offset of the RAM size word in the device payload: general register word 24.
@(private = "file")
DEVICE_RAM_SIZE :: cpu.REGISTER_OFFSET + 4 * 24

// Where the parts of one snapshot lie in its file.
@(private = "file")
Snapshot_Layout :: struct {
	ram_bytes:                  u32,
	cpu_start, ram_start, size: int,
}

// The v11 snapshot size for this machine's RAM.
snapshot_size :: proc(machine: ^Machine) -> int {
	return SNAPSHOT_CPU_END + int(machine.ram_bytes) + cpu.ROM_BYTES + cpu.DEVICE_BYTES
}

save_snapshot :: proc(machine: ^Machine, data: []byte) -> bool {
	if len(data) != snapshot_size(machine) {
		return false
	}

	words: [cpu.CPU_SNAPSHOT_WORDS]u64
	cpu.cons32_cpu_save(machine.cpu_state, &words[0])
	copy(data, string(SNAPSHOT_HEADER))
	endian.put_u32(data[len(SNAPSHOT_HEADER):SNAPSHOT_CPU_START], .Little, machine.ram_bytes)
	for word, index in words {
		offset := SNAPSHOT_CPU_START + index * 8
		endian.put_u64(data[offset:offset + 8], .Little, word)
	}
	ram_end := SNAPSHOT_CPU_END + len(machine.ram)
	copy(data[SNAPSHOT_CPU_END:ram_end], machine.ram)
	copy(data[ram_end:ram_end + cpu.ROM_BYTES], machine.rom)
	copy(data[ram_end + cpu.ROM_BYTES:], machine.devices)
	return true
}

// Restores a v11 snapshot of the machine's RAM size. A rejected snapshot leaves the machine
// unchanged.
restore_snapshot :: proc(machine: ^Machine, data: []byte) -> bool {
	layout, ok := snapshot_layout(data)
	if !ok || layout.ram_bytes != machine.ram_bytes || len(data) != layout.size {
		return false
	}
	ram_end := layout.ram_start + int(layout.ram_bytes)
	devices := data[ram_end + cpu.ROM_BYTES:]
	if !payload_valid(devices, layout) {
		return false
	}

	words: [cpu.CPU_SNAPSHOT_WORDS]u64
	for &word, index in words {
		offset := layout.cpu_start + index * 8
		word, _ = endian.get_u64(data[offset:offset + 8], .Little)
	}
	if cpu.cons32_cpu_restore(machine.cpu_state, &words[0]) == 0 {
		return false
	}
	copy(machine.ram, data[layout.ram_start:ram_end])
	copy(machine.rom, data[ram_end:ram_end + cpu.ROM_BYTES])
	copy(machine.devices, devices)
	machine.profile = {}
	update_bus_profile_version(machine, u32(words[SNAPSHOT_CPU_PROFILE_WORD]))
	return true
}

// A message that names both sizes when the snapshot that starts with data is for a RAM size other
// than the machine's, or "" otherwise. The message is allocated with context.temp_allocator.
snapshot_ram_mismatch :: proc(machine: ^Machine, data: []byte) -> string {
	layout, ok := snapshot_layout(data)
	if !ok || layout.ram_bytes == machine.ram_bytes {
		return ""
	}
	return fmt.tprintf(
		"snapshot RAM is %d bytes but the machine has %d bytes",
		layout.ram_bytes,
		machine.ram_bytes,
	)
}

// Reads the version and RAM size from the start of a snapshot.
@(private = "file")
snapshot_layout :: proc(data: []byte) -> (Snapshot_Layout, bool) {
	if len(data) < SNAPSHOT_CPU_START || string(data[:len(SNAPSHOT_HEADER)]) != SNAPSHOT_HEADER {
		return {}, false
	}
	ram_bytes, _ := endian.get_u32(data[len(SNAPSHOT_HEADER):SNAPSHOT_CPU_START], .Little)
	if !ram_size_valid(ram_bytes) {
		return {}, false
	}
	return {
		ram_bytes = ram_bytes,
		cpu_start = SNAPSHOT_CPU_START,
		ram_start = SNAPSHOT_CPU_END,
		size = SNAPSHOT_CPU_END + int(ram_bytes) + cpu.ROM_BYTES + cpu.DEVICE_BYTES,
	}, true
}

// Validates a device payload, whose RAM size word must equal the header's size.
@(private = "file")
payload_valid :: proc(devices: []byte, layout: Snapshot_Layout) -> bool {
	word, _ := endian.get_u32(devices[DEVICE_RAM_SIZE:][:4], .Little)
	return word == layout.ram_bytes && cpu.cons32_devices_valid(&devices[0]) != 0
}
