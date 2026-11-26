// error: redefinition.c:5:5: error: redefinition of 'f'
int f(void) { return 1; }

int g(void) { return 2; }
int f(void) { return 3; }
