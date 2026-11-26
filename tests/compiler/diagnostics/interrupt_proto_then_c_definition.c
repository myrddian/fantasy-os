// error: units/interrupt_proto.HC:1:14: error: conflicting declarations of 'Tick': declared earlier without 'interrupt'
// with: units/interrupt_proto.HC
// A C definition and a HolyC32 'interrupt' prototype of the same name disagree, in either file
// order. This file is first, so the C definition is parsed first and the prototype is the one reported.
// The reverse order is interrupt_proto_before_c_definition.HC.
void Tick(void)
{
}
