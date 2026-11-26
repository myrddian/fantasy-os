// error: holyc_misc.HC:17:10: error: argument 2 of 'F' has no default value
// error: holyc_misc.HC:18:13: error: too many arguments: 'F' takes 2
// error: holyc_misc.HC:19:5: error: 'G' needs arguments; write &G for its address
// error: holyc_misc.HC:25:5: error: empty case range 5 ... 1
// error: holyc_misc.HC:29:1: error: return outside a function
// error: holyc_misc.HC:31:18: error: 'Cons' takes 2 arguments
// Misused HolyC32 calls, case ranges and top-level statements.
I32 F(I32 a = 1, I32 b)
{
    return a + b;
}

I32 G(I32 a);

U0 H()
{
    F(1, );
    F(1, 2, );
    G;
}

U0 K(I32 v)
{
    switch (v) {
    case 5 ... 1:
        break;
    }
}
return;

U32 L() { return Cons(1, 2, 3); }
