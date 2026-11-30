#include "ssa.h"

/*
 * Clocks of the machine's instructions, for the SSA back end's cost model (docs/superpowers/specs/
 * 2026-11-30-compiler-ssa-design.md, step 4). Measured on the simulator, not assumed; each figure
 * says how, so a later ISA version can be measured again the same way.
 */

/* The clocks of a LIT.long (a 32-bit literal, three slots) and of a short LIT. The rows "DROP",
 * "LIT short + DROP" and "LIT.long + DROP" of `make bench-xch` (tools/xchbench/op.odin) run 64 of
 * each between two NOPs against none and divide: 1.00, 2.00 and 5.00 clocks, so a short LIT is 1
 * clock and a LIT.long 4. Measured 2026-12-01 on native stack v6. */
const int ssa_cost_lit_long = 4;
const int ssa_cost_lit_short = 1;
