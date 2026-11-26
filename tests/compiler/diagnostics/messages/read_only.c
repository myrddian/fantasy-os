// error: read_only.c:5:11: error: cannot assign to read-only variable 'limit'
int main(void)
{
    const int limit = 3;
    limit = 4;
    return limit;
}
