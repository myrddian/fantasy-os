// error: string_unterminated.c:4:21: error: unterminated string literal
int main(void)
{
    const char *s = "abc;
    return 0;
}
