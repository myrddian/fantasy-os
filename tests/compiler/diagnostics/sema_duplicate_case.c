enum { RED = 1, GREEN };

int f(int x)
{
    switch (x) {
    case 1: return 1;
    case GREEN: return 2;
// error: sema_duplicate_case.c:9:5: error: duplicate case value 1
    case RED: return 3;
// error: sema_duplicate_case.c:11:5: error: duplicate case value 2
    case 1 + 1: return 4;
    default: return 0;
// error: sema_duplicate_case.c:14:5: error: multiple default labels in one switch
    default: return 5;
    }
}
