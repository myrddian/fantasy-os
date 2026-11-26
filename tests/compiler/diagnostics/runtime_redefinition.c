// A user definition of a runtime function is an error at the user's definition: the runtime's
// functions are strong symbols and there is no way to replace one.
// error: runtime_redefinition.c:4:10: error: redefinition of 'strlen' (also defined by the runtime)
unsigned strlen(const char *s) { return 0; }

int main(void)
{
    return (int)strlen("x");
}
