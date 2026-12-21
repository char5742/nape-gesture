#ifndef NT_FIXED_DEMO_H
#define NT_FIXED_DEMO_H
#include "nt_touch.h"
#include "nt_usb.h"
#ifdef NT_LAUNCHER
#include "nt_scroll.h"
#endif

// 入力や送信先を外から指定できない固定試験。実機操作との同時使用を認めない。
extern int nt_take_demo(bool ready);
struct nt_demo {
    struct nt_touch touches;
#ifdef NT_LAUNCHER
    struct nt_scroll pair;
#endif
    uint32_t next, since;
    unsigned step;
    int kind;
};

static void nt_demo_step(struct nt_demo *d, struct nt_touch *real, uint32_t now,
                         uint8_t stable, uint8_t raw, bool recent, bool ready) {
    bool idle = ready && !stable && !raw && !recent && !real->held && !real->closing;
    int requested = nt_take_demo(idle && !d->kind);
    if (!d->kind) {
#ifdef NT_LAUNCHER
        if (!idle || requested < 1 || requested > 4) return;
#else
        if (!idle || requested < 1 || requested > 3) return;
#endif
        *d = (struct nt_demo){.kind=requested, .since=now, .next=now};
#ifdef NT_LAUNCHER
        if (requested==4) nt_scroll_press(&d->pair);
        else
#endif
            nt_edges(&d->touches, NT_BUTTON04, NT_BUTTON04, true);
    }
#ifdef NT_LAUNCHER
    // 専用検査窓用の短い縦移動。方向・距離・時刻は外部指定できない。
    if (d->kind==4) {
        if (!ready || now-d->since>1200u) {
            nt_scroll_reset(&d->pair);
            d->kind=0;
            return;
        }
        if (!idle) nt_scroll_release(&d->pair);
        if (d->pair.held && (int32_t)(now-d->next)>=0) {
            if (d->step++<25) nt_scroll_move(&d->pair,0,5);
            else nt_scroll_release(&d->pair);
            d->next=now+8u;
        }
        nt_scroll_tick(&d->pair,now,nt_usb_send);
        if (!nt_scroll_busy(&d->pair)) d->kind=0;
        return;
    }
#endif
    struct nt_touch *t=&d->touches;
    if (!ready || now-d->since > 1600u) {
        nt_offline(t);
        d->kind=0;
        return;
    }
    if (!idle && t->held) {
        // 人が動かしたときは直ちに試験変位を破棄し、開始済みの接触だけを閉じる。
        if (t->active.started) t->active.target=t->active.shown;
        t->active.back=false;
        nt_edges(t,0,NT_BUTTON04,true);
    }
    if (t->held && (int32_t)(now-d->next)>=0) {
        // 8ms刻みで40単位ずつ。短い往復と左右の各一回のみ。
        unsigned i=d->step++;
        d->next=now+8u;
        if (d->kind==1 && i<48u) nt_motion(t,i<24u ? -8 : 8,0);
        else if (d->kind>=2 && i<64u) nt_motion(t,d->kind==2 ? -8 : 8,0);
        else nt_edges(t,0,NT_BUTTON04,true);
    }
    nt_tick(t,now,nt_usb_send);
    if (!t->held && !t->closing) d->kind=0;
}
#endif
