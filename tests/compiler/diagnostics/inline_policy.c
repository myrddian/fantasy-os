// error: conflicting inline specifiers
// error: inline specifier applies only to functions

__always_inline int f(void);
__noinline int f(void);
__noinline int object;
