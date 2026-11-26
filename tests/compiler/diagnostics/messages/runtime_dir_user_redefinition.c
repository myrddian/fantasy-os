// A user directory named runtime is not the runtime: the second definition is an ordinary
// redefinition, reported where it is, with no mention of the runtime.
// error: units/runtime/dup_b.c:1:5: error: redefinition of 'twice'
// not: also defined by the runtime
// with: units/runtime/dup_b.c
int twice(int x) { return x + x; }

int main(void)
{
    return twice(2);
}
