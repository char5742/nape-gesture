#include "nt_angle.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

// 入力エンジンの既存の回転と同じ向きにした値を与える。
static void rotated_input(unsigned original, int32_t x, int32_t y, int32_t *u, int32_t *v) {
    const int32_t xx[] = {x,-y,-x,y}, yy[] = {y,x,-y,-x};
    *u = xx[original-1];
    *v = yy[original-1];
}

static void sweep(unsigned original, unsigned angle) {
    struct nt_angle a = {0};
    double rad = angle * (acos(-1.0) / 180.0);
    double c = cos(rad), s = sin(rad);
    int32_t sum_x = 0, sum_y = 0, actual_x = 0, actual_y = 0;
    for (int i = 0; i < 1024; ++i) {
        int32_t x = i < 512 ? 1 : (i % 2 ? -2048 : 2048);
        int32_t y = i < 512 ? 0 : (i % 4 < 2 ? 2048 : -2048);
        int32_t dx, dy;
        rotated_input(original,x,y,&dx,&dy);
        nt_rotate(&a,original,angle,&dx,&dy);
        actual_x += dx;
        actual_y += dy;
        sum_x += x;
        sum_y += y;
        assert(fabs(actual_x - (sum_x*c - sum_y*s)) < 0.50001);
        assert(fabs(actual_y - (sum_x*s + sum_y*c)) < 0.50001);
        if (angle % 90 == 0) {
            int32_t ex, ey;
            rotated_input(angle/90+1,x,y,&ex,&ey);
            assert(dx == ex && dy == ey);
        }
        dx = dy = 0;
        nt_rotate(&a,original,angle,&dx,&dy);
        assert(!dx && !dy);
    }
    int32_t dx, dy;
    rotated_input(original,-sum_x,-sum_y,&dx,&dy);
    nt_rotate(&a,original,angle,&dx,&dy);
    assert(actual_x + dx == 0 && actual_y + dy == 0);
    assert(!a.remainder_x && !a.remainder_y);
}

static void change(unsigned original, unsigned angle) {
    struct nt_angle a = {0}, b = {0};
    int32_t x = 1, y = 0, u = 1, v = 0;
    nt_rotate(&a,1,30,&x,&y);
    assert(a.remainder_x && a.remainder_y);
    x = 1;
    y = 0;
    nt_rotate(&a,original,angle,&x,&y);
    nt_rotate(&b,original,angle,&u,&v);
    assert(x == u && y == v);
    assert(a.remainder_x == b.remainder_x && a.remainder_y == b.remainder_y);
}

int main(void) {
    for (unsigned original = 1; original <= 4; ++original)
        for (unsigned angle = 0; angle < 360; ++angle)
            sweep(original,angle);
    change(2,30);
    change(1,31);
    change(2,120);
    change(0,30);
    change(1,360);
    change(5,30);
    struct nt_angle a = {0};
    int32_t x = INT32_MIN, y = INT32_MAX;
    nt_rotate(&a,1,45,&x,&y);
    assert(x == INT32_MIN && y == -1);
    puts("合格　元の向き4種×絶対角360種。微動・最大入力・静止・逆行・残差消去・不正値・整数境界を確認。");
    return 0;
}
