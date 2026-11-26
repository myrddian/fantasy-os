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
			fmt.eprintln("Usage: cons32-monitor [--clocks N | --max-clocks N] [--rom FILE] [--save FILE] [--trace-micro]")
			fmt.eprintln("       [PROGRAM.c32u | --native PROGRAM.c32n | --restore FILE]")
			fmt.eprintln("       [--disk FILE] [--disk-out FILE] [--frame FILE] [--wav FILE] [--text FILE]")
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
	if options.max_clocks != 0 {
		// A budgeted run executes whole chunks without a trace, so long programs stay quiet.
		before = run_budget(&system, options.max_clocks)
		remaining = 0
	}
	for remaining > 0 && before.phase != .Halted && before.phase != .Faulted {
		// One edge at a time, so the MIR before the edge is the word that retires on it.
		result := machine.step_micro(&system, 1, bus_trace)
		after := result.state
		remaining -= result.clocks
		if is_native && after.native.dispatches != before.native.dispatches {
			address := u32(cpu.cons32_cpu_observe(system.cpu_state, .IR_Address))
			fmt.printfln("clock %02d  PC %08X  %v", after.clocks, address, native.Opcode(after.native.ir))
		}
		if result.retired != 0 && show_micro {
			trace(&system, before, after)
		}
		before = after
	}
	fmt.printfln("%v at uPC=%03X after %d clocks   A0=%d A1=%d A2=%d M0=%d M1=%d",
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
			fmt.eprintfln("CPU fault: Micro_Trap reason %d", (before.instruction >> 45) & 255)
		} else {
			fmt.eprintfln("CPU fault: %v", before.fault)
		}
		return false
	}
	if before.phase == .Halted {
		return is_native || options.program != "" || options.restore != "" || before.a[2] == 3
	}
	if options.max_clocks != 0 {
		fmt.eprintfln("Clock budget exhausted after %d clocks", before.clocks)
		return false
	}
	if !options.explicit_clocks {
		fmt.eprintln("Microprogram clock budget exhausted")
		return false
	}
	return true
}

// Runs 4,096-clock chunks until the machine halts or faults, or the budget is spent.
run_budget :: proc(system: ^machine.Machine, budget: u32) -> machine.State {
	remaining := budget
	state := machine.inspect(system)
	for remaining > 0 && state.phase != .Halted && state.phase != .Faulted {
		result, _ := machine.run_clocks(system, min(remaining, machine.MAX_CLOCKS))
		state = result.state
		if result.clocks == 0 {
			break
		}
		remaining -= result.clocks
	}
	return state
}

print_native_state :: proc(system: ^machine.Machine, state: machine.State) {
	native_state := state.native
	fmt.printf("PC=%08X SP=%08X RP=%08X HP=%08X", native_state.npc, native_state.dsp,
		native_state.rsp, state.a[3])
	if top, ok := machine.native_tos(system); ok {
		fmt.printf(" TOS=%08X", top)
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
	if count != microcode.IMAGE_SIZE || string(data[:len(microcode.IMAGE_HEADER)]) != microcode.IMAGE_HEADER {
		fmt.eprintfln("%s: invalid CONS-32 image size or header", path)
		return false
	}
	program, parsed := microcode.read_image(data[:count])
	if !parsed || !machine.load_program(system, &program) {
		fmt.eprintfln("%s: invalid control word or dispatch entry", path)
		return false
	}
	return true
}
