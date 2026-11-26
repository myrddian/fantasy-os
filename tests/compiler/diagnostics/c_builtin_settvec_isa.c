// error: c_builtin_settvec_isa.c:10:5: error: '__builtin_settvec' needs native ISA v3; compile with --isa=3
// __builtin_settvec (spec/lang/c-builtins-v1.md#trap-handler) emits SETTVEC, which a C32N v2
// image cannot hold, so it is an error without --isa=3.
#include <stdint.h>

uint32_t frame[19];

void on_trap(void)
{
    __builtin_settvec(frame, on_trap);
}
