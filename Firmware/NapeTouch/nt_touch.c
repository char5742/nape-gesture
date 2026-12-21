#include "nt_touch.h"
#include "nt_packet.h"

// 0.7の方向判定と追いつき量。倍率だけはマウスの相対量から接点座標への仮換算。
// 横約520カウント、縦約440カウントで中心から端。実機での校正は未実施。
enum { SCALE = 5, STEP = 12 * SCALE, PERIOD_MS = 4 };

static int32_t magnitude(int32_t x) { return x < 0 ? -x : x; }
static int32_t cap(int32_t x, int32_t limit) {
    return x < -limit ? -limit : x > limit ? limit : x;
}

void nt_reset(struct nt_touch *t) { *t = (struct nt_touch){0}; }

// 既に触れた分だけを閉じる。新しい押下は前の離指完了まで独立して蓄積する。
static void release(struct nt_touch *t, bool cancel) {
    struct nt_stroke *s = &t->active;
    if (!t->closing && (s->axis == NT_X || s->axis == NT_Y) &&
        s->started) {
        t->tail = *s;
        if (cancel || s->back) t->tail.target = 0;
        t->closing = true;
    }
    if (!s->started && !t->blocked && !cancel)
        t->reason = s->axis == NT_WAIT || s->axis == NT_REJECTED ? NT_AMBIGUOUS : NT_CONGESTED;
    *s = (struct nt_stroke){0};
    t->held = false;
    t->blocked = false;
}

// 物理的な押下と送信可能状態は別管理。切断で送信待ちだけを捨て、解放まで捕捉する。
void nt_offline(struct nt_touch *t) {
    if (!t->blocked && (t->held || t->closing)) t->reason = NT_INTERRUPTED;
    t->active = t->tail = (struct nt_stroke){0};
    t->closing = t->timed = false;
    t->blocked = t->held;
}

void nt_interrupt(struct nt_touch *t) {
    bool held = t->held;
    if (held) release(t, true);
    t->held = t->blocked = held;
    if (held || t->closing) t->reason = NT_INTERRUPTED;
    if (t->closing && !t->tail.lifted) t->tail.target = 0;
}

uint8_t nt_edges(struct nt_touch *t, uint8_t stable, uint8_t changed, bool enabled) {
    if (!enabled) nt_offline(t);
    if (stable & NT_BUTTON04) {
        if (!t->held) {
            t->held = true;
            t->blocked = !enabled || !(changed & NT_BUTTON04);
            t->reason = t->blocked ? NT_NOT_READY : NT_OK;
        }
    } else if (t->held) {
        release(t, false);
    }
    return (uint8_t)(changed & ~NT_BUTTON04);
}

bool nt_motion(struct nt_touch *t, int32_t dx, int32_t dy) {
    if (!t->held) return false;
    if (t->blocked) return true;
    struct nt_stroke *s = &t->active;
    if ((!dx && !dy) || s->axis == NT_REJECTED) return true;
    // センサーは符号付き12ビット。回転後は+2048も届く。
    dx = cap(dx, 2048);
    dy = cap(dy, 2048);
    if (s->axis == NT_WAIT) {
        s->x += dx;
        s->y += dy;
        ++s->samples;
        s->nx += dx != 0;
        s->ny += dy != 0;
        int32_t a = magnitude(s->x), b = magnitude(s->y);
        int32_t major = a > b ? a : b, minor = a > b ? b : a;
        // 小数の丸めを避けて、副軸の平均一歩を差し引く。
        if ((a > b ? s->nx : s->ny) < 2 || major < 8 ||
            (major - minor - 3) * s->samples < minor) {
            if (s->samples == 128) s->axis = NT_REJECTED;
            return true;
        }
        s->axis = a > b ? NT_X : NT_Y;
        dx = s->x;
        dy = s->y;
    }
    int32_t move = s->axis == NT_X ? dx : dy;
    if (move) {
        // 端を超えた量をため込まず、反転は次の1カウントから反映する。
        s->target = (int16_t)cap(s->target + move * SCALE, s->axis == NT_X ? NT_CENTER_X_LIMIT : NT_CENTER_Y_LIMIT);
        s->back = !s->target || ((move < 0) != (s->target < 0));
    }
    return true;
}

void nt_tick(struct nt_touch *t, uint32_t now_ms, nt_sink send) {
    struct nt_stroke *s = t->closing ? &t->tail : &t->active;
    if (s->axis != NT_X && s->axis != NT_Y) return;
    if (t->timed && now_ms - t->last_ms < PERIOD_MS) return;
    enum nt_phase phase;
    int16_t position = s->shown;
    if (!s->started) phase = NT_BEGIN;
    // 接近と接地を区別する。初回接地までは基準点を維持し、変位は目標値に保持する。
    else if (!s->grounded) phase = NT_MOVE;
    else if (s->lifted) phase = NT_EMPTY;
    else if (t->closing && s->target == position) phase = NT_END;
    else {
        // 停止中も同じ接点と更新した時刻を送る。
        phase = NT_MOVE;
        position += (int16_t)cap(s->target - position, STEP);
    }
    uint8_t report[NT_PACKET_CAP];
    size_t n = nt_encode(report, now_ms, t->serial, phase,
                         s->axis == NT_X ? position : 0, s->axis == NT_Y ? position : 0);
    // 非同期転送の受付に失敗した場合は接点状態を進めない。
    if (!n || n > sizeof report || !send(report,n)) return;
    t->last_ms = now_ms;
    t->timed = true;
    ++t->serial;
    s->shown = position;
    s->started = true;
    if (phase == NT_MOVE) s->grounded = true;
    if (phase == NT_END) s->lifted = true;
    if (phase == NT_EMPTY) {
        *s = (struct nt_stroke){0};
        t->closing = false;
    }
}
