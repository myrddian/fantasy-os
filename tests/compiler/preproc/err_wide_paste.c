// error: err_wide_paste.c:5:9: error: wide character and string literals are not supported
// error: err_wide_paste.c:6:10: error: wide character and string literals are not supported
// error: err_wide_paste.c:7:9: error: wide character and string literals are not supported
#define cat(a, b) a ## b
int x = cat(L, "x");
char c = cat(L, 'a');
int y = cat(L, "x") "y";
