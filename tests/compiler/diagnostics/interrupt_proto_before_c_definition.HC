// error: units/c_definition.c:1:6: error: conflicting declarations of 'Tick': declared earlier as an interrupt handler
// with: units/c_definition.c
// The HolyC32 interrupt prototype comes first, so the C definition is the one reported.
interrupt U0 Tick();
