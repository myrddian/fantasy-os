int *ip;
char *cp;
const int *cip;
struct a { int x; } sa;
struct b { int x; } sb;

void f(int n)
{
// error: sema_incompatible.c:10:8: error: incompatible pointer types in assignment
    ip = cp;
// error: sema_incompatible.c:12:8: error: incompatible integer to pointer conversion in assignment
    ip = n;
// error: sema_incompatible.c:14:7: error: incompatible pointer to integer conversion in assignment
    n = ip;
// error: sema_incompatible.c:16:8: error: assignment discards 'const' qualifier
    ip = cip;
// error: sema_incompatible.c:18:8: error: incompatible types in assignment
    sa = sb;
}
