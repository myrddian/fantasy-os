// error: sema_static_assert.c:2:1: error: static assertion failed: int is not 2 bytes
_Static_assert(sizeof(int) == 2, "int is not 2 bytes");
int x;
// error: sema_static_assert.c:5:16: error: static assertion expression is not an integer constant
_Static_assert(x, "x");
