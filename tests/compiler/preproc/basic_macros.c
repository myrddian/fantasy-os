// Object-like and function-like macros, # and ##.
#define N 42
#define EMPTY
#define ADD(a, b) ((a) + (b))
#define STR(x) #x
#define CAT(a, b) a ## b
#define NOARGS() done
int n = N EMPTY;
int s = ADD(N, 1);
const char *t = STR( a  +   "q\n" '\'' );
int CAT(var, 7) = CAT(0x, 1F);
NOARGS() NOARGS
ADD(
  1,
  2);
CAT(+, =) CAT(<<, =) CAT(, x) CAT(y, ) CAT(, )
