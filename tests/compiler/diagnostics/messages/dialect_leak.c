// HolyC32-only constructs in a C file: one error each, naming HolyC32 and saying what to do.
// The words asm, U0 and class stay ordinary identifiers (sema/c_identifiers.c), and a bare
// string statement inside a function is valid C, so it is not reported. 'device ... @' is in
// dialect_leak_device.c, because the preprocessor stops the compile at the '@'.
// error: dialect_leak.c:18:1: error: 'class' is HolyC32; use struct or compile with -HC
// error: dialect_leak.c:19:1: error: 'U32' is a HolyC32 type; use 'unsigned int' or compile with -HC
// error: dialect_leak.c:20:1: error: 'device' declarations are HolyC32; use a volatile pointer to the address, or compile with -HC
// error: dialect_leak.c:21:1: error: 'interrupt' handlers are HolyC32; use __interrupt in C, or compile the handler as HolyC32 (-HC or a .HC file)
// error: dialect_leak.c:22:1: error: top-level statements are HolyC32; put the code in a function or compile with -HC
// error: dialect_leak.c:23:1: error: top-level statements are HolyC32 (a bare string prints there); put the code in a function or compile with -HC
// error: dialect_leak.c:25:31: error: default arguments are HolyC32; pass every argument in C, or compile with -HC
// error: dialect_leak.c:35:12: error: case ranges are HolyC32; write one case per value, or compile with -HC
// error: dialect_leak.c:37:5: error: 'asm' blocks are HolyC32; compile with -HC, or write the operation in C
// error: dialect_leak.c:38:5: error: 'I8' is a HolyC32 type; use 'char' or compile with -HC
// error: dialect_leak.c:39:10: error: empty argument positions are HolyC32; pass every argument in C, or compile with -HC
// error: dialect_leak.c:40:12: error: 'Fix' is a HolyC32 intrinsic; there is no C equivalent, compile with -HC
// error: dialect_leak.c:41:13: error: 'U8' is a HolyC32 type; use 'unsigned char' or compile with -HC
class Point { int x; };
U32 counter;
device U32 TEXT_MODE_REG;
interrupt U0 Tick() { }
Run(1);
"hello", 5;

int with_default(int a, int b = 3)
{
    return a + b;
}

int f(int a, int b, int c)
{
    "a bare string is a valid C statement";
    switch (a) {
    case 1:
    case 2 ... 5: return 1;
    }
    asm { NOP }
    I8 small = 1;
    f(1, , 3);
    return Fix(c);
    return (U8)b;
}
