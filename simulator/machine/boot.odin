package machine

import "cons32:microcode"

@(private)
boot_program :: proc() -> microcode.Program {
	A0 :: 1
	A1 :: 2
	A2 :: 3
	M0 :: microcode.SCRATCH_COUNT + 1
	M1 :: M0 + 1
	ONE :: microcode.M_ONE
	DISCARD :: microcode.DEST_DISCARD
	program := microcode.empty_program()
	words := [?]u64{
		microcode.alu(.ADD, 0, ONE, A0),           // A0 = 1
		microcode.alu(.ADD, 0, ONE, M0),           // M0 = 2
		microcode.field(.DEPOSIT, 0, 0, M1, 4, 3), // M1 = 0x21
		microcode.field(.EXTRACT, 0, 1, A1, 4, 3), // A1 = 2
		microcode.alu(.SUB, 1, 0, DISCARD),        // Compare A1 with M0
		microcode.jump(.JZ, 8),                    // Take the success path on equality
		microcode.alu(.PASS_M, 0, ONE, A2),        // Failure marker A2 = 1
		microcode.jump(.HALT),                     // Failure halt
		microcode.alu(.ADD, 1, ONE, A2),           // Success marker A2 = 3
		microcode.jump(.HALT),                     // Success halt
	}
	copy(program.control[:], words[:])
	return program
}
