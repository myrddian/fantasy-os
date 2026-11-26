// with: units/sema_multi_file_b.c
struct shape { int sides; };
int count = 1;
extern struct shape square;
int area(int side);
// error: sema_multi_file_b.c:3:5: error: redefinition of 'count'
// error: sema_multi_file_b.c:5:14: error: conflicting types for 'square'
// error: sema_multi_file_b.c:6:6: error: conflicting types for 'area'
