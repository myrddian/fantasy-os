// expect: 0x2A
// cc: --auto-inline
// asm-not: CALL small
// asm: CALL keep_call

__shared U32 counter;

inline U32 small(U32 x)
{
    return x + counter;
}

__noinline U32 keep_call(U32 x)
{
    return x - 1;
}

__always_inline U32 twice(U32 x)
{
    return x + x;
}

I32 main()
{
    counter = 3;
    return keep_call(twice(small(17)) + 3);
}
