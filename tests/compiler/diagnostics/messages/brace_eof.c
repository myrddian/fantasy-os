// error: brace_eof.c:6:17: error: expected '}'
// An unbalanced brace is reported at the last real token of the file.
int main(void)
{
    if (1) {
        return 0;
