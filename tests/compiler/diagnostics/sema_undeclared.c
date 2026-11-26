int f(void)
{
// error: sema_undeclared.c:4:12: error: use of undeclared identifier 'missing'
    return missing + 1;
}
// error: sema_undeclared.c:7:15: error: use of undeclared identifier 'g'
int h(void) { g(1); return 0; }
