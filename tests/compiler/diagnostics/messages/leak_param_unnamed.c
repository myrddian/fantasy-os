// error: leak_param_unnamed.c:5:8: error: 'U32' is a HolyC32 type; use 'unsigned int' or compile with -HC
// error: leak_param_unnamed.c:6:14: error: 'U32' is a HolyC32 type; use 'unsigned int' or compile with -HC
// error: leak_param_unnamed.c:7:7: error: 'I16' is a HolyC32 type; use 'short' or compile with -HC
// not: old-style
int g2(U32);
int a(int x, U32);
int b(I16, int y);
