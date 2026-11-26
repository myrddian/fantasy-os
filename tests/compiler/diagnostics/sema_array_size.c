int n = 4;
// error: sema_array_size.c:3:7: error: array size is not an integer constant
int a[n];
// error: sema_array_size.c:5:7: error: array size is negative
int b[-1];

void f(int m)
{
// error: sema_array_size.c:10:12: error: array size is not an integer constant
    char v[m];
}
