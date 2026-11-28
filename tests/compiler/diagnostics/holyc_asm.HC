// error: holyc_asm.HC:12:18: error: unknown asm mnemonic 'FROB'
// error: holyc_asm.HC:13:15: error: 'ADD' takes no operand
// error: holyc_asm.HC:14:11: error: 'LIT' needs an operand
// error: holyc_asm.HC:15:16: error: use of undeclared identifier 'missing'
// error: holyc_asm.HC:16:16: error: asm operand '&local' must name a global object or function
// error: holyc_asm.HC:17:17: error: context code must be 0 to 18
// Malformed asm blocks. Positions: the mnemonic, the stray or missing operand, the identifier.
U0 F()
{
    I32 local;

    asm { LIT 1; FROB; DROP }
    asm { ADD 3 }
    asm { LIT }
    asm { LIT &missing; DROP }
    asm { LIT &local; DROP }
    asm { RDCTX 19; DROP }
}
