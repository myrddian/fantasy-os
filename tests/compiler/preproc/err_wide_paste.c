// error: err_wide_paste.c:11:9: error: wide character and string literals are not supported
// error: err_wide_paste.c:12:10: error: wide character and string literals are not supported
// error: err_wide_paste.c:13:9: error: wide character and string literals are not supported
// error: err_wide_paste.c:14:9: error: wide character and string literals are not supported
// error: err_wide_paste.c:15:9: error: wide character and string literals are not supported
// error: err_wide_paste.c:16:9: error: wide character and string literals are not supported
// error: err_wide_paste.c:17:5: error: wide character and string literals are not supported
// Used wide literals made by ##, joined or next to a placemarker on either side, stay wide.
#define cat(a, b) a ## b
#define id(x) x
int x = cat(L, "x");
char c = cat(L, 'a');
int y = cat(L, "x") "y";
int w = cat(, L"x");
int v = cat(, L'a');
int u = cat(L"y", ) id(L'b');
#if cat(, L'a')
#endif
