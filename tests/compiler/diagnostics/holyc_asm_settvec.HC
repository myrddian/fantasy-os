// error: holyc_asm_settvec.HC:5:11: error: 'SETTVEC' needs native ISA v3; compile with --isa=3
// SETTVEC is a native ISA v3 instruction, so an asm block accepts it only with --isa=3.
U0 F()
{
    asm { SETTVEC }
}
