// error: err_macro_args.c:4:1: error: macro 'F' expects 2 arguments, got 3
// error: err_macro_args.c:5:1: error: unterminated argument list invoking macro 'F'
#define F(a, b) a b
F(1, 2, 3)
F(1, 2
