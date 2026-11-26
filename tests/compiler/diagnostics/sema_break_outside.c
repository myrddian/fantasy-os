void f(int x)
{
    if (x) {
// error: sema_break_outside.c:5:9: error: break outside of a loop or switch
        break;
    }
    switch (x) {
    case 1:
// error: sema_break_outside.c:10:9: error: continue outside of a loop
        continue;
    }
}
