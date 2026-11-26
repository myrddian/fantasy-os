#include <stdio.h>

void test_video_layout(void);
void test_video_bus(void);
void test_video_frame(void);

int main(void)
{
    test_video_layout();
    test_video_bus();
    test_video_frame();
    puts("video tests passed");
    return 0;
}
