void f(void)
{
again:
// error: sema_labels.c:5:10: error: use of undeclared label 'nowhere'
    goto nowhere;
// error: sema_labels.c:7:1: error: redefinition of label 'again'
again:
    goto again;
}
