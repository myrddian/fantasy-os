// error: arg_count.c:6:15: error: expected 2 arguments, got 3
int add(int a, int b);

int main(void)
{
    return add(1, 2, 3);
}
