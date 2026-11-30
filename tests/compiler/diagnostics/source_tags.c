__shared int ticks;
__device int reg;
volatile int plain_volatile;

struct Queue {
    __shared int head;
} queue;

void f(void)
{
    int *p;

// error: source_tags.c:14:7: error: assignment discards '__shared' qualifier
    p = &ticks;
// error: source_tags.c:16:7: error: assignment discards '__device' qualifier
    p = &reg;
// error: source_tags.c:18:7: error: assignment discards '__shared' qualifier
    p = &queue.head;
// error: source_tags.c:20:7: error: assignment discards 'volatile' qualifier
    p = &plain_volatile;
}

int untagged;
// error: source_tags.c:25:21: error: conflicting types for 'untagged'
extern __shared int untagged;
