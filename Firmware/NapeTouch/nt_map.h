#ifndef NT_MAP_H
#define NT_MAP_H
#include "nt_scroll.h"
#include "nt_settings.h"
#include "nt_angle.h"
#include <string.h>

struct nt_map {
    struct nt_settings cfg;
    struct nt_angle angle;
    struct nt_scroll pair;
    uint8_t owner, mode, consumed, raw_gesture;
    uint16_t down[7];
};
typedef void (*nt_button_output)(uint16_t,bool);

static inline uint16_t nt_button_code(struct nt_action a) {
    if (a.kind==1) return a.code;
    if (a.kind==2) return 0x8000u | ((uint16_t)a.mods<<7) | a.code;
    return 0;
}
static inline void nt_map_clear(struct nt_map *m, nt_button_output emit) {
    for (int i=0;i<7;i++) if (m->down[i]) emit(m->down[i],false);
    *m=(struct nt_map){.cfg=m->cfg};
}
// 押下中は設定を差し替えず、先に押したボタンだけが接点を所有する。
static inline uint8_t nt_map_buttons(struct nt_map *m, struct nt_touch *four,
                                    uint8_t stable,uint8_t raw,uint8_t edges,
                                    bool ready,nt_button_output emit) {
    uint8_t pass=edges;
    m->raw_gesture=0;
    if (!ready) {
        nt_edges(four,0,NT_BUTTON04,false);
        nt_scroll_reset(&m->pair);
        m->mode=0;
    }
    for (unsigned i=0;i<7;i++) {
        uint8_t bit=1u<<i;
        struct nt_action a=m->cfg.actions[i];
        if (!a.kind) continue;
        pass&=~bit;
        if (a.kind>=4) m->raw_gesture|=(raw|stable)&bit;
        if (!(edges&bit) || (stable&bit)) continue;
        if (m->down[i]) {
            emit(m->down[i],false);
            m->down[i]=0;
        }
        if (m->owner==bit) {
            if (m->mode==4) nt_edges(four,0,NT_BUTTON04,ready);
            if (m->mode==5) nt_scroll_release(&m->pair);
            m->owner=m->mode=0;
            m->angle=(struct nt_angle){0};
        }
    }
    m->consumed&=stable;
    for (unsigned i=0;i<7;i++) {
        uint8_t bit=1u<<i;
        if (!(edges&stable&bit)) continue;
        struct nt_action a=m->cfg.actions[i];
        if (a.kind==4 || a.kind==5) {
            m->consumed|=bit;
            if (m->owner || !ready) continue;
            m->owner=bit;
            m->angle=(struct nt_angle){0};
            // 前の別種の接触を閉じるまでは混在させない。
            if (a.kind==4 && !nt_scroll_busy(&m->pair)) {
                m->mode=4;
                nt_edges(four,NT_BUTTON04,NT_BUTTON04,true);
            } else if (a.kind==5 && !four->closing && !four->held) {
                m->mode=5;
                nt_scroll_press(&m->pair);
            }
        } else if ((m->down[i]=nt_button_code(a))) emit(m->down[i],true);
    }
    return pass;
}
static inline bool nt_map_ring(const struct nt_map *m, int delta,nt_button_output emit) {
    struct nt_action a=m->cfg.actions[delta>0?8:7];
    if (!delta || !a.kind) return false;
    uint16_t code=nt_button_code(a);
    if (code) { emit(code,true); emit(code,false); }
    return true;
}
// 旧レイヤー補正済みの座標に対して設置角との差だけを適用する。
static inline bool nt_map_motion(struct nt_map *m,struct nt_touch *four,
                                 unsigned original,int32_t *x,int32_t *y) {
    if (m->cfg.flags&4) nt_rotate(&m->angle,original,m->cfg.angle,x,y);
    if (m->mode==4) return nt_motion(four,*x,*y);
    if (m->mode==5) {
        nt_scroll_move(&m->pair,m->cfg.flags&1?-*x:*x,m->cfg.flags&2?-*y:*y);
        return true;
    }
    return m->consumed || m->raw_gesture;
}
#endif
