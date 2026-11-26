int a[2] = { 1, 2,
// error: sema_initializers.c:3:5: error: excess elements in array initializer
    3 };
// error: sema_initializers.c:5:13: error: initializer-string for char array is too long
char s[2] = "abc";
int n;
// error: sema_initializers.c:8:9: error: initializer element is not a compile-time constant
int m = n;
struct p { int x; } q = {
// error: sema_initializers.c:11:6: error: no member named 'y' in 'struct p'
    .y = 1 };
// error: sema_initializers.c:13:15: error: array index 3 is out of bounds
int b[3] = { [3] = 1 };
