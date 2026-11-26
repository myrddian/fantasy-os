// error: holyc_interrupt_call.HC:11:5: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// error: holyc_interrupt_call.HC:12:16: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// A HolyC32 call of an interrupt handler (ruling R5). Installing it with SetInterruptHandler
// stays legal. Positions: the handler's name at each call.
interrupt U0 Tick()
{
}

U0 F()
{
    Tick();
    I32 x = 1; Tick();
    SetInterruptHandler(Tick);
}
