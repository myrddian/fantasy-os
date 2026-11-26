// "..." searches the including file's directory first, <...> searches only -I and the runtime.
#include "inc/a.h"
#include "inc/a.h"
#include <sys_only.h>
#include "sys_only.h"
#define HDR <sys_only.h>
#include HDR
after_includes __FILE__ __LINE__
