// error: holyc_interrupt_proto.HC:9:4: error: conflicting declarations of 'A': declared earlier as an interrupt handler
// error: holyc_interrupt_proto.HC:14:14: error: conflicting declarations of 'B': declared earlier without 'interrupt'
// error: holyc_interrupt_proto.HC:18:20: error: interrupt handler 'C' cannot take parameters
// A prototype and the definition of a function must agree on 'interrupt'; a prototype is held
// to the handler rules. Positions: the name of the declaration that disagrees, the parameter.
interrupt U0 A();
SetInterruptHandler(A);

U0 A()
{
}

U0 B();
interrupt U0 B()
{
}

interrupt U0 C(I32 x);
