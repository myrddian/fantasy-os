int add(int a, int b);
int one(int a);
int at_least(int a, int b, ...);

int f(void)
{
// error: sema_arg_count.c:8:15: error: expected 2 arguments, got 1
    return add(1) + add(1, 2)
// error: sema_arg_count.c:10:14: error: expected 1 argument, got 3
        + one(1, 2, 3)
// error: sema_arg_count.c:12:19: error: expected at least 2 arguments, got 1
        + at_least(1) + at_least(1, 2, 3, 4);
}
