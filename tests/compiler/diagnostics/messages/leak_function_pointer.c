// error: leak_function_pointer.c:3:1: error: 'U32' is a HolyC32 type; use 'unsigned int' or compile with -HC
// error: leak_function_pointer.c:7:5: error: 'I32' is a HolyC32 type; use 'int' or compile with -HC
U32 (*fp)(void);

void f(void)
{
    I32 (*cb)(int);
}
