package mcp

import "core:encoding/json"
import "cons32:simulator/machine"

// The cpu_inspect reply: the machine state plus the trap registers of native ISA v3. A18 holds
// the trap frame address and A19 the handler. The frame is decoded while a trap is delivered
// (A18 not zero and STATUS 1), and omitted otherwise.
Inspection :: struct {
	using _: machine.State,
	trap_frame: u32,
	trap_handler: u32,
	trap: Maybe(machine.Trap_Frame) `json:"trap,omitempty"`,
}

// Also the reply of machine_reset, so a reset and a fresh machine inspect alike.
cpu_inspect :: proc(system: ^machine.Machine, id: json.Value) -> bool {
	state := machine.inspect(system)
	registers: [2]u32
	machine.read_scratch(system, .A, 18, 2, registers[:])
	result := Inspection{state, registers[0], registers[1], nil}
	if frame, ok := machine.read_trap_frame(system); ok {
		result.trap = frame
	}
	return tool_result(id, result)
}
