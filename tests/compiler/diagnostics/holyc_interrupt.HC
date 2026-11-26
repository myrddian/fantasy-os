// error: holyc_interrupt.HC:9:23: error: interrupt handler 'Tick' cannot take parameters
// error: holyc_interrupt.HC:13:15: error: interrupt handler 'Bad' must return U0
// error: holyc_interrupt.HC:20:5: error: interrupt handler 'Inner' must be defined at file scope
// error: holyc_interrupt.HC:23:1: error: 'interrupt' applies only to function definitions
// error: holyc_interrupt.HC:28:5: error: cannot call interrupt handler 'Tick' directly; install it with SetInterruptHandler
// error: holyc_interrupt.HC:29:25: error: 'SetInterruptHandler' needs an interrupt handler
// Misplaced and misused interrupt handlers. Positions: a parameter at its name, a return type
// at the handler's name, a nested or non-function use at its 'interrupt'.
interrupt U0 Tick(I32 x)
{
}

interrupt I32 Bad()
{
    return 1;
}

U0 F()
{
    interrupt U0 Inner()
    {
    }
interrupt I32 counter;
}

U0 G()
{
    Tick(1);
    SetInterruptHandler(&G);
}
