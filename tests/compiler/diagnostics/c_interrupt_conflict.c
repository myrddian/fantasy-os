// error: c_interrupt_conflict.c:9:6: error: conflicting declarations of 'tick': declared earlier as an interrupt handler
// A C prototype that says __interrupt is compared with the definition, as every HolyC32
// declaration is (spec/lang/c-builtins-v1.md#interrupt-handlers). A C prototype without it is
// not compared, so a C file can still declare a HolyC32 handler to take its address.
__interrupt void tick(void);
void other(void);
void __interrupt other(void) { }

void tick(void)
{
}
