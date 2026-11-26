void v(void)
{
// error: sema_return.c:4:5: error: void function should not return a value
    return 1;
}

int i(void)
{
// error: sema_return.c:10:5: error: non-void function should return a value
    return;
}

char *p(void)
{
// error: sema_return.c:16:12: error: incompatible integer to pointer conversion in return
    return 5;
}
