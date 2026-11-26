// error: holyc_interrupt_call.HC:13:5: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// error: holyc_interrupt_call.HC:14:16: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// error: holyc_interrupt_call.HC:15:7: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// error: holyc_interrupt_call.HC:16:8: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// A HolyC32 call of an interrupt handler (ruling R5). Installing it with SetInterruptHandler
// stays legal. Positions: the handler's name at each call, also through * (review fix).
interrupt U0 Tick()
{
}

U0 F()
{
    Tick();
    I32 x = 1; Tick();
    (*Tick)();
    (**Tick)();
    SetInterruptHandler(Tick);
}
