// error: err_redefine.c:5:9: error: macro 'OBJ' redefined
#define OBJ (1-1)
#define OBJ /* white space */ (1-1) /* other */
#define FN(a) ( a )
#define OBJ (0)
