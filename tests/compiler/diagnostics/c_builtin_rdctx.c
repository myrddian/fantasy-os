// error: c_builtin_rdctx.c:9:28: error: '__builtin_rdctx' needs a context register code from 0 to 18
// error: c_builtin_rdctx.c:10:28: error: '__builtin_rdctx' needs a context register code from 0 to 18
// error: c_builtin_rdctx.c:11:12: error: '__builtin_rdctx' takes 1 argument
// __builtin_rdctx takes one context register code, an integer constant from 0 to 18
// (spec/lang/c-builtins-v1.md).
unsigned read(int code)
{
    unsigned sum = __builtin_rdctx(7);
    sum += __builtin_rdctx(19);
    sum += __builtin_rdctx(code);
    return __builtin_rdctx();
}
