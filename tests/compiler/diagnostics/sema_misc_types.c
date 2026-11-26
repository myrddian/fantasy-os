struct incomplete;
// error: sema_misc_types.c:3:19: error: variable has incomplete type 'struct incomplete'
struct incomplete v;
// error: sema_misc_types.c:5:9: error: invalid application of 'sizeof' to an incomplete type
int s = sizeof(struct incomplete);
// error: sema_misc_types.c:7:7: error: function cannot return an array
int (f(void))[3];
// error: sema_misc_types.c:9:1: error: complex types are not supported
_Complex c;
int g(int x)
{
// error: sema_misc_types.c:13:12: error: indirection requires pointer operand
    return *x;
}
// error: sema_misc_types.c:16:24: error: called object is not a function or function pointer
int h(int x) { return x(); }
