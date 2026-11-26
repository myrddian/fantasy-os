// __FILE__, __LINE__, #line and #undef.
#define WHERE __FILE__ : __LINE__
first __LINE__ WHERE
#define X 1
X
#undef X
X
#undef NEVER_DEFINED
#line 100
at_100 __LINE__
at_101 __LINE__
#line 200 "renamed.c"
WHERE
