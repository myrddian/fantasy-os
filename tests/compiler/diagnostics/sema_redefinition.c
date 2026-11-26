int x = 1;
// error: sema_redefinition.c:3:5: error: redefinition of 'x'
int x = 2;
int f(void) { return 0; }
// error: sema_redefinition.c:6:5: error: redefinition of 'f'
int f(void) { return 1; }
char y;
// error: sema_redefinition.c:9:5: error: conflicting types for 'y'
int y;
int z;
// error: sema_redefinition.c:12:12: error: static declaration of 'z' follows non-static declaration
static int z;
typedef int T;
// error: sema_redefinition.c:15:14: error: conflicting types for 'T'
typedef char T;
void g(void)
{
    int a;
// error: sema_redefinition.c:20:9: error: redefinition of 'a'
    int a;
}
