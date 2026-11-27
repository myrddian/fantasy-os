#include "copblit.h"

#include <cons32.h>

#define ONE 256
#define CENTER_X 320
#define CENTER_Y 306

typedef struct Point {
    int32_t x;
    int32_t y;
} Point;

typedef struct Vertex {
    int32_t x;
    int32_t y;
    int32_t z;
} Vertex;

typedef struct Edge {
    int32_t x;
    int32_t dx;
} Edge;

static const Vertex mesh[6] = {
    {116, 0, 0}, {-116, 0, 0}, {0, 100, 0}, {0, -100, 0}, {0, 0, 116}, {0, 0, -116},
};

static const uint32_t faces[8][3] = {
    {4, 0, 2}, {4, 2, 1}, {4, 1, 3}, {4, 3, 0}, {5, 2, 0}, {5, 1, 2}, {5, 3, 1}, {5, 0, 3},
};

/* A parabolic half-wave approximates signed 8.8 sine over a 256-step turn. */
int32_t demo_sine(uint32_t phase)
{
    int32_t point = (int32_t)(phase & 127u);
    int32_t amplitude = (point * (128 - point)) >> 4;
    return (phase & 128u) != 0 ? -amplitude : amplitude;
}

static void project(uint32_t frame, Point points[6])
{
    uint32_t yaw = frame * 3 + 26;
    uint32_t pitch = frame * 2 + 18;
    int32_t yaw_sine = demo_sine(yaw);
    int32_t yaw_cosine = demo_sine(yaw + 64);
    int32_t pitch_sine = demo_sine(pitch);
    int32_t pitch_cosine = demo_sine(pitch + 64);

    for (uint32_t i = 0; i < 6; i++) {
        const Vertex *p = &mesh[i];
        int32_t depth = (p->z * yaw_cosine - p->x * yaw_sine) / ONE;
        points[i].x = CENTER_X + (p->x * yaw_cosine + p->z * yaw_sine) / ONE;
        points[i].y = CENTER_Y + (p->y * pitch_cosine - depth * pitch_sine) / ONE;
    }
}

bool demo_fill(int32_t x, int32_t y, uint32_t width, uint32_t height, uint32_t color)
{
    uint32_t status;

    *CONS32_BLIT_DST_XY = CONS32_PACK_XY(x, y);
    *CONS32_BLIT_SIZE = CONS32_PACK_XY(width, height);
    *CONS32_BLIT_COLOR = color;
    *CONS32_BLIT_START = CONS32_BLIT_FILL;
    do {
        status = *CONS32_BLIT_STATUS;
    } while (status & CONS32_BLIT_BUSY);
    return CONS32_BLIT_RESULT(status) == 0;
}

static Edge edge(Point first, Point last)
{
    Edge result;
    result.dx = (last.x - first.x) * ONE / (last.y - first.y);
    result.x = first.x * ONE + result.dx / 2;
    return result;
}

static bool spans(Edge left, Edge right, int32_t y, int32_t end, uint32_t color)
{
    while (y < end) {
        /* Pixel centres at n + 1/2. Both fixed-point x positions are positive. */
        int32_t first = (left.x + ONE / 2 - 1) >> 8;
        int32_t last = (right.x + ONE / 2 - 1) >> 8;
        if (last > first && !demo_fill(first, y, (uint32_t)(last - first), 1, color)) {
            return false;
        }
        left.x += left.dx;
        right.x += right.dx;
        y++;
    }
    return true;
}

static void sort_by_y(Point *a, Point *b)
{
    if (a->y > b->y) {
        Point old = *a;
        *a = *b;
        *b = old;
    }
}

static int32_t area(Point a, Point b, Point c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

static bool draw_triangle(Point a, Point b, Point c, uint32_t color)
{
    if (area(a, b, c) <= 0) {
        return true;
    }
    sort_by_y(&a, &b);
    sort_by_y(&b, &c);
    sort_by_y(&a, &b);

    Edge long_edge = edge(a, c);
    bool long_left = area(a, b, c) > 0;
    if (a.y != b.y) {
        Edge short_edge = edge(a, b);
        if (!spans(long_left ? long_edge : short_edge, long_left ? short_edge : long_edge, a.y, b.y,
                   color)) {
            return false;
        }
    }
    if (b.y != c.y) {
        Edge short_edge = edge(b, c);
        long_edge.x += long_edge.dx * (b.y - a.y);
        return spans(long_left ? long_edge : short_edge, long_left ? short_edge : long_edge, b.y,
                     c.y, color);
    }
    return true;
}

static bool draw_shadow(void)
{
    for (int32_t y = -5; y <= 5; y++) {
        int32_t radius = 72 - 2 * y * y;
        if (!demo_fill(CENTER_X - radius, 429 + y, (uint32_t)(2 * radius), 1, SHADOW_INDEX)) {
            return false;
        }
    }
    return true;
}

bool demo_draw_object(uint32_t frame)
{
    Point points[6];
    if (!draw_shadow()) {
        return false;
    }
    project(frame, points);
    for (uint32_t i = 0; i < 8; i++) {
        const uint32_t *face = faces[i];
        if (!draw_triangle(points[face[0]], points[face[1]], points[face[2]], FACE_INDEX + i)) {
            return false;
        }
    }
    return true;
}
