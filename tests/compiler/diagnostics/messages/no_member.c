// error: no_member.c:7:14: error: no member named 'b' in 'struct S'
struct S { int a; };

int main(void)
{
    struct S s = {0};
    return s.b;
}
