int f(int x)
{
// error: sema_syntax.c:4:15: error: expected expression
    return x +;
}
int ok(void) { return 1; }
// error: sema_syntax.c:8:12: error: expected parameter declaration
int g(int, 3);
