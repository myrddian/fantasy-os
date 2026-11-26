// error: c_set_interrupt_handler.c:6:5: error: 'SetInterruptHandler' is a HolyC32 intrinsic; use __builtin_setivec in C, or compile with -HC
// The HolyC32 intrinsic that has a C builtin names it (spec/lang/c-builtins-v1.md).
void tick(void);
void f(void)
{
    SetInterruptHandler(tick);
}
