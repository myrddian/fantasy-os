package monitor

import "core:fmt"
import "core:os"
import "cons32:microcode"
import "cons32:native"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

main :: proc() {
	options, err := parse_options(os.args[1:])
	if err != "" {
		fmt.eprintln(err)
		if err != "Image path must be non-empty" {
			fmt.eprintln("Usage: cons32-monitor [--clocks N] [--rom FILE] [--save FILE] [--trace-micro]")
			fmt.eprintln("       [PROGRAM.c32u | --native PROGRAM.c32n | --restore FILE]")
			fmt.eprintln("       [--disk FILE] [--disk-out FILE] [--frame FILE] [--wav FILE]")
		}
		os.exit(2)
	}
	if !run_program(options) {
		os.exit(1)
	}
}

run_program :: proc(options: Options) -> bool {
	system: machine.Machine
	if !machine.init(&system) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		return false
	}
	defer machine.destroy(&system)

	if options.rom != "" && !load_rom_file(&system, options.rom) {
		return false
	}
	if options.disk != "" && !load_disk_file(&system, options.disk) {
		return false
	}
	switch {
	case options.restore != "":
		if !restore_file(&system, options.restore) {
			return false
		}
		fmt.printfln("CONS-32 snapshot %s", options.restore)
	case options.program != "":
		if !load_image(&system, options.program) {
			return false
		}
		fmt.printfln("CONS-32 microprogram %s", options.program)
	case options.native_program != "":
		if !load_native_file(&system, options.native_program) {
			return false
		}
		fmt.printfln("CONS-32 native program %s", options.native_program)
	case:
		fmt.println("CONS-32 boot microprogram")
	}
	before := machine.inspect(&system)
	remaining := options.clocks
	is_native := options.native_program != ""
	show_micro := !is_native || options.trace_micro
	bus_trace := trace_bus if show_micro else nil
	for remaining > 0 && before.phase != .Halted && before.phase != .Faulted {
		result := machine.step_micro(&system, remaining, bus_trace)
		after := result.state
		remaining -= result.clocks
		if result.retired != 0 {
			if is_native && after.instruction == microcode.dispatch(0, 0, 8, 0) {
				fmt.printfln("clock %02d  PC %08X  %v", after.clocks, after.a[0] - 4,
					native.Opcode(after.m_operand))
			}
			if show_micro {
				trace(before, after)
			}
		}
		before = after
	}
	fmt.printfln("%v at uPC=%02X after %d clocks   A0=%d A1=%d A2=%d M0=%d M1=%d",
		before.phase, before.micro_pc, before.clocks,
		before.a[0], before.a[1], before.a[2], before.m[0], before.m[1])
	if is_native {
		print_native_state(&system, before)
	}
	if options.save != "" && !save_file(&system, options.save) {
		return false
	}
	if !export_devices(&system, options) {
		return false
	}
	if before.fault != .None {
		if before.fault == .Micro_Trap {
			fmt.eprintfln("CPU fault: Micro_Trap reason %d", before.instruction & 255)
		} else {
			fmt.eprintfln("CPU fault: %v", before.fault)
		}
		return false
	}
	if before.phase == .Halted {
		return is_native || options.program != "" || options.restore != "" || before.a[2] == 3
	}
	if !options.explicit_clocks {
		fmt.eprintln("Microprogram clock budget exhausted")
		return false
	}
	return true
}

print_native_state :: proc(system: ^machine.Machine, state: machine.State) {
	sp := state.a[1]
	fmt.printf("PC=%08X SP=%08X RP=%08X HP=%08X", state.a[0], sp, state.a[2], state.a[3])
	if sp >= native.DATA_BOTTOM && sp < native.DATA_TOP {
		if top, ok := machine.peek_ram_word(system, sp); ok {
			fmt.printf(" TOS=%08X", top)
		}
	}
	fmt.println()
}

trace_bus :: proc(edge: machine.Bus_Edge) {
	request := edge.request
	fmt.printf("clock %02d  BUS %v [%08X] lanes=%X", edge.clock,
		request.command, request.address, request.lanes)
	if request.command == .Write {
		fmt.printf(" data=%08X", request.data)
	}
	switch {
	case edge.failed:
		fmt.println(" ERROR")
	case !edge.ready:
		fmt.println(" WAIT")
	case request.command == .Read:
		fmt.printfln(" READY data=%08X", edge.data)
	case:
		fmt.println(" READY")
	}
}

load_image :: proc(system: ^machine.Machine, path: string) -> bool {
	data: [microcode.IMAGE_SIZE + 1]byte
	count, ok := read_file(path, data[:])
	if !ok {
		return false
	}
	program, parsed := microcode.read_image(data[:count])
	if !parsed {
		fmt.eprintfln("%s: invalid CONS-32 image size or header", path)
		return false
	}
	if !machine.load_program(system, &program) {
		fmt.eprintfln("%s: invalid control word or dispatch entry", path)
		return false
	}
	return true
}

trace :: proc(before, after: machine.State) {
	word := after.instruction
	kind := microcode.Micro_Class((word >> 46) & 3)
	operation := (word >> 42) & 15
	fmt.printf("clock %02d  uPC %02X  ", after.clocks, before.micro_pc)
	switch kind {
	case .JUMP:
		jump := microcode.Jump_Op(operation)
		switch jump {
		case .HALT:
			fmt.println("HALT")
		case .TRAP:
			fmt.printfln("TRAP %d", word & 255)
		case .RET:
			fmt.printfln("RET -> uPC %02X  return depth %d", after.micro_pc, after.return_depth)
		case .CALL:
			fmt.printfln("CALL %02X -> uPC %02X  return depth %d",
				word & 255, after.micro_pc, after.return_depth)
		case .JMP, .JZ, .JNZ, .JN, .JNN, .JC, .JNC:
			fmt.printfln("%v %02X -> uPC %02X", jump, word & 255, after.micro_pc)
		}
		return
	case .DISPATCH:
		fmt.printfln("DISPATCH [%02X] -> uPC %02X", after.dispatch_index, after.micro_pc)
		return
	case .ALU:
		if operation == microcode.LOAD_OP || operation == microcode.STORE_OP {
			fmt.printfln("%s -> uPC %02X", "LOAD" if operation == microcode.LOAD_OP else "STORE",
				after.micro_pc)
			return
		}
		fmt.printf("ALU %v", microcode.Alu_Op(operation))
	case .BYTE:
		position := (word >> 22) & 31
		width := ((word >> 17) & 31) + 1
		fmt.printf("BYTE %v [%d+%d]", microcode.Byte_Op(operation), position, width)
	}

	fmt.printf("  A=%08X M=%08X", after.a_operand, after.m_operand)
	destination := int((word >> 27) & 63)
	switch {
	case destination == 0:
		fmt.print("  -> discard")
	case destination <= cpu.SCRATCH_WORDS:
		index := destination - 1
		fmt.printf("  -> A%d=%08X", index, after.a[index])
	case:
		index := destination - 1 - cpu.SCRATCH_WORDS
		fmt.printf("  -> M%d=%08X", index, after.m[index])
	}
	fmt.printfln("  Z=%d N=%d C=%d", after.flags & 1, (after.flags >> 1) & 1, (after.flags >> 2) & 1)
}
