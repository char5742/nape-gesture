#include "nt_scroll.h"
#include "nt_packet.h"

enum { WAIT_MOTION, LANDING, SLIDING, AT_EDGE, LIFTED };
/* 4指と同じセンサー倍率、送信周期。4msあたり仮想面の約5mm以内。
 * 送信停止時の保留量はセンサー最大1標本分までに制限する。 */
enum { GAIN = 5, INTERVAL_MS = 4, STRIDE = 240, LIMIT = 2048 * GAIN };

void nt_scroll_reset(struct nt_scroll *s)
{
    *s = (struct nt_scroll){0};
}

bool nt_scroll_busy(const struct nt_scroll *s)
{
    return s->held || s->state != WAIT_MOTION || s->dx || s->dy || s->queued;
}

void nt_scroll_press(struct nt_scroll *s)
{
    if (s->held)
        return;
    /* 直前の離指や空報が終わる前の再押下は別の接触として扱う。 */
    s->queued = nt_scroll_busy(s);
    s->held = true;
}

static int32_t cap(int32_t v, int32_t limit)
{
    return v < -limit ? -limit : v > limit ? limit : v;
}

static int32_t accumulate(int32_t pending, int32_t delta)
{
    return cap(pending + GAIN * cap(delta, 2048), LIMIT);
}

void nt_scroll_move(struct nt_scroll *s, int32_t dx, int32_t dy)
{
    if (!s->held)
        return;
    if (s->queued) {
        s->next_dx = accumulate(s->next_dx, dx);
        s->next_dy = accumulate(s->next_dy, dy);
    } else {
        s->dx = accumulate(s->dx, dx);
        s->dy = accumulate(s->dy, dy);
    }
}

void nt_scroll_release(struct nt_scroll *s)
{
    s->held = false;
}

void nt_scroll_tick(struct nt_scroll *s, uint32_t now, nt_sink send)
{
    if (!send || (s->timed && now - s->last_ms < INTERVAL_MS))
        return;
    bool reached_edge = false;
    enum nt_phase phase;
    int32_t x = s->x, y = s->y;
    switch (s->state) {
    case WAIT_MOTION:
        if (!s->dx && !s->dy)
            return;
        phase = NT_BEGIN;
        break;
    case LANDING:
        phase = NT_MOVE;
        break;
    case SLIDING: {
        /* 追加の慣性を出さず、標本を送り切った次の周期で離す。
         * 静止したまま押されているときだけ同じ位置を送り続ける。 */
        if (!s->dx && !s->dy && (!s->held || s->queued)) {
            phase = NT_END;
            break;
        }
        int32_t ax = s->dx < 0 ? -s->dx : s->dx;
        int32_t ay = s->dy < 0 ? -s->dy : s->dy;
        int32_t major = ax > ay ? ax : ay;
        x += major > STRIDE ? s->dx * STRIDE / major : s->dx;
        y += major > STRIDE ? s->dy * STRIDE / major : s->dy;
        if (cap(x, NT_CENTER_X_LIMIT) != x || cap(y, NT_CENTER_Y_LIMIT) != y) {
            /* 面の端では移動を保留し、静止・離指・空報の順に閉じる。
             * 次の接地まで中心への戻りを移動として送らない。 */
            x = s->x;
            y = s->y;
            reached_edge = true;
        }
        phase = NT_MOVE;
        break;
    }
    case AT_EDGE:
        phase = NT_END;
        break;
    default:
        phase = NT_EMPTY;
        break;
    }
    uint8_t report[NT_PACKET_CAP];
    size_t n = nt_encode_pair(report, now, phase, (int16_t)x, (int16_t)y);
    /* 未受付の報告で接点状態を進めない。 */
    if (!n || !send(report, n))
        return;
    s->timed = true;
    s->last_ms = now;
    if (phase == NT_EMPTY) {
        s->state = WAIT_MOTION;
        s->x = s->y = 0;
        if (s->queued && !s->dx && !s->dy) {
            s->dx = s->next_dx;
            s->dy = s->next_dy;
            s->next_dx = s->next_dy = 0;
            s->queued = false;
        }
    } else if (phase == NT_END) {
        s->state = LIFTED;
    } else if (phase == NT_BEGIN) {
        s->state = LANDING;
    } else if (reached_edge) {
        s->state = AT_EDGE;
    } else {
        s->dx -= x - s->x;
        s->dy -= y - s->y;
        s->x = (int16_t)x;
        s->y = (int16_t)y;
        s->state = SLIDING;
    }
}
