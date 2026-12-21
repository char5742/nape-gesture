#ifndef NAPE_NT_TOUCH_H
#define NAPE_NT_TOUCH_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// 自作基板定義では01、02、03、04、M1、M2、丸の順。純正設定用の列番号とは異なる。
#define NT_BUTTON04 (1u << 3)
enum nt_axis { NT_WAIT, NT_X, NT_Y, NT_REJECTED };
struct nt_stroke {
    int32_t x, y;
    int16_t target, shown;
    uint8_t samples, nx, ny;
    enum nt_axis axis;
    bool back, started, grounded, lifted;
};

enum nt_reason { NT_OK, NT_NOT_READY, NT_INTERRUPTED, NT_CONGESTED, NT_AMBIGUOUS };
struct nt_touch {
    struct nt_stroke active, tail;
    uint32_t last_ms;
    uint8_t serial;
    bool held, blocked, closing, timed;
    enum nt_reason reason;
};
typedef bool (*nt_sink)(const uint8_t *, size_t);
void nt_reset(struct nt_touch *t);
void nt_offline(struct nt_touch *t);
void nt_interrupt(struct nt_touch *t);
uint8_t nt_edges(struct nt_touch *t, uint8_t stable, uint8_t changed, bool enabled);
bool nt_motion(struct nt_touch *t, int32_t dx, int32_t dy);
void nt_tick(struct nt_touch *t, uint32_t now_ms, nt_sink send);
#endif
