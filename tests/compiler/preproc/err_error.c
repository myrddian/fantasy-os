// error: err_error.c:5:2: error: #error stop "here" 42
#if 0
#error skipped
#endif
#error stop   "here" 42
