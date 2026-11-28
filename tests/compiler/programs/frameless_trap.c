// trap: 9
// cc: --frameless-leaves
// asm-seq: ENTER 0 | LIT 13

static volatile unsigned divisor;

static unsigned divide(void)
{
    return 13u / divisor;
}

int main(void)
{
    return (int)divide();
}
