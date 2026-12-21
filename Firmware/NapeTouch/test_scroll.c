#include "nt_scroll.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct nt_scroll s;
static uint32_t now, previous_ms;
static int state, x, y, total_x, total_y, starts, lifts, empty, reports, holds;
static bool reject, has_time;

static int signed13(unsigned bits)
{
    return (int)((bits & 8191u) ^ 4096u) - 4096;
}

/* 接点の移動だけを積算する。離指・再接地の位置差は移動に含めない。 */
static bool decode(const uint8_t *p, size_t n)
{
    if (reject)
        return false;
    assert(!has_time || now - previous_ms >= 4u);
    previous_ms = now;
    has_time = true;
    ++reports;
    assert(n == 30 || n == 12);
    assert(p[0] == 2 && p[8] == 0x31);
    for (int i = 1; i <= 6; ++i)
        assert(!p[i]);
    assert(p[9] + 256u * p[10] + 65536u * p[11] == ((now * 8u + 4u) & 0xffffffu));
    if (n == 12) {
        assert(!p[7] && state == 7);
        ++empty;
        state = 0;
        return true;
    }
    assert(p[7] == 1);
    int next = p[15] >> 5;
    int cx = 0, cy = 0;
    for (int i = 0; i < 2; ++i) {
        const uint8_t *c = p + 12 + i * 9;
        int px = signed13(c[0] + 256u*c[1]);
        int py = -signed13(c[1]/32u + 8u*c[2] + 2048u*c[3]);
        assert((c[3] >> 5) == next && ((c[3] >> 2) & 7) == 2 + i);
        assert((c[8] & 15) == 1 + i && (c[7] != 0) == (next != 7));
        if (!i) {
            cx = px + 480;
            cy = py;
        } else {
            assert(px == cx + 480 && py == cy);
        }
    }
    assert(abs(cx) <= 2600 && abs(cy) <= 2200);
    if (next == 3) {
        ++starts;
        assert(!state && !cx && !cy);
    } else if (next == 4) {
        assert(state == 3 || state == 4);
        if (state == 3)
            assert(!cx && !cy);
        if (state == 4 && cx == x && cy == y)
            ++holds;
        assert(abs(cx - x) <= 240 && abs(cy - y) <= 240);
        total_x += cx - x;
        total_y += cy - y;
    } else {
        assert(next == 7 && state == 4 && cx == x && cy == y);
        ++lifts;
    }
    x = cx;
    y = cy;
    state = next;
    return true;
}

static void tick(int ms)
{
    while (ms-- > 0)
        nt_scroll_tick(&s, ++now, decode);
}

static void finish(void)
{
    nt_scroll_release(&s);
    tick(400);
    assert(!nt_scroll_busy(&s) && !state);
    int n = reports;
    nt_scroll_move(&s, 99, 33);
    tick(100);
    assert(n == reports);
}

int main(void)
{
    now = UINT32_MAX - 7u;
    nt_scroll_reset(&s);
    nt_scroll_press(&s);
    assert(nt_scroll_busy(&s));
    tick(8);
    nt_scroll_release(&s);
    assert(!nt_scroll_busy(&s) && !reports);

    for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b) {
            if (!a && !b)
                continue;
            total_x = total_y = 0;
            nt_scroll_press(&s);
            nt_scroll_move(&s, 5 * a, 7 * b);
            tick(12);
            assert(total_x == 25*a && total_y == 35*b);
            int prior = holds;
            tick(100);
            assert(holds == prior + 25);
            nt_scroll_move(&s, -8 * a, -11 * b);
            tick(4);
            assert(total_x == -15*a && total_y == -20*b);
            nt_scroll_release(&s);
            tick(4);
            assert(state == 7);
            tick(4);
            assert(!state && !nt_scroll_busy(&s));
        }
    puts("合格　無移動・縦横・斜め全方向・反転・静止保持・即時離指・時刻周回");

    total_x = total_y = 0;
    int first = starts;
    nt_scroll_press(&s);
    for (int i = 0; i < 500; ++i) {
        nt_scroll_move(&s, 13, -9);
        tick(4);
    }
    finish();
    assert(starts > first + 10 && starts == lifts && lifts == empty);
    assert(total_x == 32500 && total_y == -22500);
    puts("合格　長距離での再接地・端での未送信分保持・合計変位一致");

    nt_scroll_press(&s);
    nt_scroll_move(&s, 1, -1);
    reject = true;
    tick(10);
    assert(!state);
    reject = false;
    tick(9);
    assert(state == 4 && x == 5 && y == -5);
    nt_scroll_release(&s);
    reject = true;
    tick(20);
    assert(state == 4 && nt_scroll_busy(&s));
    nt_scroll_press(&s);
    nt_scroll_move(&s, -1, 2);
    reject = false;
    tick(17);
    assert(x == -5 && y == 10);
    finish();
    assert(starts == lifts && lifts == empty);
    nt_scroll_press(&s);
    nt_scroll_move(&s, INT_MIN, INT_MAX);
    tick(15);
    assert(state == 4);
    nt_scroll_reset(&s);
    state = 0;
    has_time = false;
    int before = reports;
    tick(50);
    assert(before == reports && !nt_scroll_busy(&s));
    nt_scroll_press(&s);
    nt_scroll_move(&s, 3, 4);
    nt_scroll_release(&s);
    finish();
    assert(x == 15 && y == 20);
    printf("合格　送信待ち・再押下・切断・再開・微動。計%d報。OSの慣性は未検証。\n", reports);
    return 0;
}
