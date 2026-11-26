// expect: 0xBFFFFF77
// Every binary operator on int (a = -7, b = 2) and unsigned (ua = 0xFFFFFFF9, ub = 2).
// Signed results: + -5, - -9, * -14, / -3, % -1, << -28, >> -2, & 0, | -5, ^ -5, and the
// comparisons == 0, != 1, < 1, <= 1, > 0, >= 0. Their sum is -69.
// Unsigned results: FFFFFFFB, FFFFFFF7, FFFFFFF2, 7FFFFFFC, 1, FFFFFFE4, 3FFFFFFE, 0,
// FFFFFFFB, FFFFFFFB, and == 0, != 1, < 0, <= 0, > 1, >= 1. Their sum mod 2^32 is BFFFFFBC.
// Total: BFFFFFBC - 69 = BFFFFF77.
int sa = -7, sb = 2;
unsigned ua = 0xFFFFFFF9u, ub = 2;

unsigned signed_ops(int a, int b)
{
    unsigned sum = 0;

    sum += a + b;
    sum += a - b;
    sum += a * b;
    sum += a / b;
    sum += a % b;
    sum += a << b;
    sum += a >> b;
    sum += a & b;
    sum += a | b;
    sum += a ^ b;
    sum += a == b;
    sum += a != b;
    sum += a < b;
    sum += a <= b;
    sum += a > b;
    sum += a >= b;
    return sum;
}

unsigned unsigned_ops(unsigned a, unsigned b)
{
    unsigned sum = 0;

    sum += a + b;
    sum += a - b;
    sum += a * b;
    sum += a / b;
    sum += a % b;
    sum += a << b;
    sum += a >> b;
    sum += a & b;
    sum += a | b;
    sum += a ^ b;
    sum += a == b;
    sum += a != b;
    sum += a < b;
    sum += a <= b;
    sum += a > b;
    sum += a >= b;
    return sum;
}

int main(void)
{
    return (int)(signed_ops(sa, sb) + unsigned_ops(ua, ub));
}
