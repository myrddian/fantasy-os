const int limit = 10;
struct point { int x; };

void f(const struct point *p, const char *s)
{
// error: sema_read_only.c:7:11: error: cannot assign to read-only
    limit = 2;
// error: sema_read_only.c:9:10: error: cannot assign to read-only
    p->x = 1;
// error: sema_read_only.c:11:9: error: cannot modify read-only
    s[0]++;
}
