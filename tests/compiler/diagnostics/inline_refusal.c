// error: cannot __always_inline 'missing': definition is unavailable
// error: cannot __always_inline 'recursive': recursive call cycle
// error: cannot __always_inline 'variadic': variadic callee
// error: cannot __always_inline 'context': native context
// error: cannot __always_inline 'mask': native context
// error: cannot __always_inline 'room': native context

__always_inline int missing(int n);
__always_inline int recursive(int n);
__always_inline int variadic(int n, ...);
__always_inline int context(void);

static int other(int n)
{
    return recursive(n - 1);
}

int recursive(int n)
{
    return n ? other(n) : 0;
}

int variadic(int n, ...)
{
    return n;
}

int context(void)
{
    return __builtin_rdctx(6);
}

__always_inline void mask(void)
{
    __builtin_di();
}

__always_inline unsigned room(void)
{
    return __builtin_stackroom();
}

int main(void)
{
    mask();
    return missing(1) + recursive(3) + variadic(2, 3) + context() + room();
}
