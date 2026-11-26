// expect: 0x38F9
// c = 200 is -56, uc 200, s = 40000 is -25536, us 40000: 14608.
// buf[i] = (char)(i * 40): 0 40 80 120 -96 -56 -16 24, sum 96: 14704.
// uc 255 + 1 wraps to 0. c 127 + 1 wraps to -128: 14576. *px += 3 makes x 8: 14584.
// _Bool b = 7 is 1: 14585 = 0x38F9.
int main(void)
{
    char c = (char)200;
    unsigned char uc = 200;
    short s = (short)40000;
    unsigned short us = 40000;
    int r = 0;
    char buf[8];
    char *p = buf;
    int i;
    int x = 5;
    int *px = &x;
    _Bool b = 7;

    r += c;
    r += uc;
    r += s;
    r += us;
    for (i = 0; i < 8; i++) {
        *p++ = (char)(i * 40);
    }
    for (i = 0; i < 8; i++) {
        r += buf[i];
    }
    uc = 255;
    uc++;
    r += uc;
    c = 127;
    c++;
    r += c;
    *px += 3;
    r += x;
    r += b;
    return r;
}
