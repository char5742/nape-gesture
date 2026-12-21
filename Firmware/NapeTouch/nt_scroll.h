#ifndef NAPE_TOUCH_SCROLL_H
#define NAPE_TOUCH_SCROLL_H
#include "nt_touch.h"

struct nt_scroll {
    int32_t dx, dy, next_dx, next_dy;
    int16_t x, y;
    uint32_t last_ms;
    uint8_t state;
    bool held, timed, queued;
};

void nt_scroll_press(struct nt_scroll *s);
void nt_scroll_move(struct nt_scroll *s, int32_t dx, int32_t dy);
void nt_scroll_release(struct nt_scroll *s);
void nt_scroll_tick(struct nt_scroll *s, uint32_t now, nt_sink send);
/* 切断時は未送信分も破棄する。通常の離指では空報まで送信を継続する。 */
void nt_scroll_reset(struct nt_scroll *s);
bool nt_scroll_busy(const struct nt_scroll *s);

#endif
