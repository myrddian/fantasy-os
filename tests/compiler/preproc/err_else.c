// error: err_else.c:5:2: error: #else after #else
// error: err_else.c:7:2: error: #endif without #if
#if 1
#else
#else
#endif
#endif
