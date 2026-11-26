// error: c_builtins_misuse.c:24:5: error: '__builtin_ei' takes 0 arguments
// error: c_builtins_misuse.c:25:5: error: '__builtin_switch_context' takes 2 arguments
// error: c_builtins_misuse.c:26:23: error: '__builtin_setivec' needs an interrupt handler
// error: c_builtins_misuse.c:27:33: error: incompatible pointer types in argument
// error: c_builtins_misuse.c:12:33: error: interrupt handler 'with_param' cannot take parameters
// error: c_builtins_misuse.c:16:17: error: interrupt handler 'with_value' must return void
// error: c_builtins_misuse.c:21:1: error: '__interrupt' applies only to functions
// error: c_builtins_misuse.c:32:5: error: cannot call interrupt handler 'ok' directly; install it with SetInterruptHandler or __builtin_setivec
// Misused C builtins and __interrupt (spec/lang/c-builtins-v1.md): argument counts, a handler
// that is not an __interrupt function, a pointer of the wrong type, and the handler rules.
#include <stdint.h>
__interrupt void with_param(int x)
{
}

__interrupt int with_value(void)
{
    return 1;
}

__interrupt int counter;
void plain(void)
{
    __builtin_ei(1);
    __builtin_switch_context(0);
    __builtin_setivec(plain);
    __builtin_switch_context(0, plain);
}

__interrupt void ok(void)
{
    ok();
}
