#include <stdio.h>

void test_video_layout(void);
void test_video_bus(void);
void test_video_frame(void);
void test_video_background(void);

int main(void)
{
    test_video_layout();
    test_video_bus();
    test_video_frame();
    test_video_background();
    puts("video tests passed");
    return 0;
}
