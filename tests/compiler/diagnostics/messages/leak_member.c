// error: leak_member.c:4:12: error: 'U32' is a HolyC32 type; use 'unsigned int' or compile with -HC
// error: leak_member.c:7:13: error: 'U8' is a HolyC32 type; use 'unsigned char' or compile with -HC
// error: leak_member.c:9:5: error: 'U16' is a HolyC32 type; use 'unsigned short' or compile with -HC
struct S { U32 a; };

struct T {
    int ok; U8 *b;
    int fine;
    U16 (*fp)(void);
};
