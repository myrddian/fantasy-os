/* The second file of sema_multi_file.c: each declaration clashes with the first file. */
struct shape { int corners; };
int count = 2;
/* The member is named differently, so this struct shape is another type. */
struct shape square;
long area(int side);
