// expect: 0x2A
// The startup passes argc 0 and a null argv: 40 + 0 + 1 * 2 = 42.
int main(int argc, char **argv)
{
    return 40 + argc + (argv == 0) * 2;
}
