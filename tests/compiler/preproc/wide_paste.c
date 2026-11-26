// A wide literal made by ## stays wide: accepted when unused or stringized.
#define cat(a, b) a ## b
#define str(x) #x
#define xstr(x) str(x)
#if 0
cat(L, "x") cat(L, 'a') cat(, L"x") cat(L'a', )
#endif
const char *s = xstr(cat(L, "x") cat(L, 'a'));
const char *t = xstr(cat(, L"x") cat(L'a', ));
