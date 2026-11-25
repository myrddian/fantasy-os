package machine

import "core:encoding/endian"
import "core:mem"
import cpu "cons32:simulator/bindings"

SNAPSHOT_V1_HEADER :: "C32S\x01\x00\x00\x00"
SNAPSHOT_HEADER :: "C32S\x02\x00\x00\x00"
SNAPSHOT_CPU_END :: len(SNAPSHOT_HEADER) + 8 * cpu.CPU_SNAPSHOT_WORDS
SNAPSHOT_RAM_END :: SNAPSHOT_CPU_END + cpu.RAM_BYTES
SNAPSHOT_ROM_END :: SNAPSHOT_RAM_END + cpu.ROM_BYTES
SNAPSHOT_SIZE :: SNAPSHOT_ROM_END + cpu.DEVICE_BYTES

save_snapshot :: proc(machine: ^Machine, data: []byte) -> bool {
	if len(data) != SNAPSHOT_SIZE {
		return false
	}

	words: [cpu.CPU_SNAPSHOT_WORDS]u64
	cpu.cons32_cpu_save(machine.cpu_state, &words[0])
	copy(data, string(SNAPSHOT_HEADER))
	for word, index in words {
		offset := len(SNAPSHOT_HEADER) + index * 8
		endian.put_u64(data[offset:offset + 8], .Little, word)
	}
	copy(data[SNAPSHOT_CPU_END:SNAPSHOT_RAM_END], machine.ram)
	copy(data[SNAPSHOT_RAM_END:SNAPSHOT_ROM_END], machine.rom)
	copy(data[SNAPSHOT_ROM_END:], machine.devices)
	return true
}

restore_snapshot :: proc(machine: ^Machine, data: []byte) -> bool {
	v1 := len(data) == SNAPSHOT_ROM_END &&
	      string(data[:len(SNAPSHOT_V1_HEADER)]) == SNAPSHOT_V1_HEADER
	if !v1 && (len(data) != SNAPSHOT_SIZE || string(data[:len(SNAPSHOT_HEADER)]) != SNAPSHOT_HEADER) {
		return false
	}
	if !v1 && cpu.cons32_devices_valid(&data[SNAPSHOT_ROM_END]) == 0 {
		return false
	}

	words: [cpu.CPU_SNAPSHOT_WORDS]u64
	for &word, index in words {
		offset := len(SNAPSHOT_HEADER) + index * 8
		word, _ = endian.get_u64(data[offset:offset + 8], .Little)
	}
	if cpu.cons32_cpu_restore(machine.cpu_state, &words[0]) == 0 {
		return false
	}
	copy(machine.ram, data[SNAPSHOT_CPU_END:SNAPSHOT_RAM_END])
	copy(machine.rom, data[SNAPSHOT_RAM_END:SNAPSHOT_ROM_END])
	if v1 {
		mem.zero_slice(machine.devices)
		cpu.cons32_devices_reset(&machine.devices[0])
	} else {
		copy(machine.devices, data[SNAPSHOT_ROM_END:])
	}
	return true
}
