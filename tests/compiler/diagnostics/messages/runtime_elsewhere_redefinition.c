// The runtime found through CONS32_RUNTIME in a directory not called runtime is still the
// runtime: the error is at the user's definition.
// runtime: copy
// error: runtime_elsewhere_redefinition.c:5:10: error: redefinition of 'strlen' (also defined by the runtime)
unsigned strlen(const char *s) { return 0; }

int main(void)
{
    return (int)strlen("x");
}
