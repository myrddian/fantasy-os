// error: leak_param_first.c:4:7: error: 'U32' is a HolyC32 type; use 'unsigned int' or compile with -HC
// error: leak_param_first.c:6:14: error: 'I8' is a HolyC32 type; use 'char' or compile with -HC
// error: leak_param_first.c:10:7: error: 'U8' is a HolyC32 type; use 'unsigned char' or compile with -HC
int g(U32 b);

int f(int a, I8 c)
{
    return a + c;
}
int h(U8 *p) { return 0; }
