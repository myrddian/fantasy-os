void f(int x, int *p)
{
// error: sema_switch.c:4:5: error: case label not within a switch statement
    case 1: ;
// error: sema_switch.c:6:13: error: statement requires expression of integer type
    switch (p) { default: ; }
    switch (x) {
// error: sema_switch.c:9:10: error: case label is not an integer constant
    case x: ;
    }
}
