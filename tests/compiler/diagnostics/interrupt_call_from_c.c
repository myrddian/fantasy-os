// error: interrupt_call_from_c.c:13:5: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// error: interrupt_call_from_c.c:14:7: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// with: units/interrupt_handler.HC
// A C file, parsed before the HolyC32 file that defines Tick as an interrupt handler, calls it
// directly: rejected once every unit is parsed (ruling R5). Taking its address stays legal.
void Tick(void);

void (*handler)(void) = Tick;

int main(void)
{
    handler = &Tick;
    Tick();
    (*Tick)();
    return 0;
}
