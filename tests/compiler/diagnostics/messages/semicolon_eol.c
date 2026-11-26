// error: semicolon_eol.c:5:14: error: expected ';'
// A missing semicolon at the end of a line is reported just after the previous token.
int main(void)
{
    int x = 1
    return x;
}
