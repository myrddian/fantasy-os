// error: err_wide.c:4:17: error: wide character and string literals are not supported
// error: err_wide.c:5:10: error: wide character and string literals are not supported
// error: err_wide.c:6:5: error: wide character and string literals are not supported
const char *w = L"x";
char c = L'a';
#if L'a'
#endif
