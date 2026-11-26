#include <stdio.h>

void test_video_layout(void);
void test_video_bus(void);

int main(void)
{
    test_video_layout();
    test_video_bus();
    puts("video tests passed");
    return 0;
}
