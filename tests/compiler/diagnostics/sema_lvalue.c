int g(void);
int a[3];

void f(int x)
{
// error: sema_lvalue.c:7:11: error: expression is not assignable
    x + 1 = 2;
// error: sema_lvalue.c:9:7: error: array type is not assignable
    a = a;
// error: sema_lvalue.c:11:5: error: cannot take the address of an rvalue
    &g();
// error: sema_lvalue.c:13:9: error: expression is not assignable
    x++ = 3;
}
