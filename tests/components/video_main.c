#include <stdio.h>

void test_video_layout(void);
void test_video_bus(void);
void test_video_frame(void);
void test_video_background(void);
void test_video_affine_bg(void);
void test_video_compose(void);
void test_video_sprite(void);
void test_video_rotate(void);
void test_video_priority(void);
void test_video_budget(void);
void test_video_valid(void);

int main(void)
{
    test_video_layout();
    test_video_bus();
    test_video_frame();
    test_video_background();
    test_video_affine_bg();
    test_video_compose();
    test_video_sprite();
    test_video_rotate();
    test_video_priority();
    test_video_budget();
    test_video_valid();
    puts("video tests passed");
    return 0;
}
