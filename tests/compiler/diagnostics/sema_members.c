struct s { int x; int x; };
// error: sema_members.c:1:23: error: duplicate member 'x'
struct t { int a; } t;
struct u;

int f(struct u *pu, int n)
{
// error: sema_members.c:9:14: error: no member named 'b' in 'struct t'
    return t.b
// error: sema_members.c:11:12: error: member reference base is not a structure or union
        + n.a
// error: sema_members.c:13:13: error: member access into incomplete type 'struct u'
        + pu->a;
}
