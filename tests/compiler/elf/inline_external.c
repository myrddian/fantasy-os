/* external_step can call back into recursive_step from another object. */
extern int external_step(int n);

__always_inline int recursive_step(int n)
{
    return n > 0 ? external_step(n - 1) : 3;
}

int driver(int n)
{
    return recursive_step(n);
}
