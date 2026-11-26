// Wide literals lex as one token: legal in skipped groups and under #, rejected only when used.
#define s(x) #x
#if 0
const wchar_t *w = L"x" L'y';
#endif
const char *a = s(L"a" L'\n');
L + Lx
