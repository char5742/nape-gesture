#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "input_engine.h"
#include "nt_demo.h"
#include "nt_packet.h"

// 実際のセンサー標本の代わりに同じ時系列を与え、送信時刻と報告の全バイトを照合する。
static unsigned tick, available, read_index, kind;
static struct {
    unsigned when;
    size_t n;
    uint8_t bytes[NT_FRAME_LEN];
} record[150];

int nt_take_demo(bool ready) {
    return ready && !tick ? (int)kind : 0;
}
bool nt_usb_send(const uint8_t *p, size_t n) {
    assert(available<150 && (n==12 || n==48));
    record[available].when=tick;
    record[available].n=n;
    memcpy(record[available++].bytes,p,n);
    return true;
}
static bool compare(const uint8_t *p, size_t n) {
    assert(read_index<available && tick==record[read_index].when);
    assert(n==record[read_index].n && !memcmp(p,record[read_index].bytes,n));
    ++read_index;
    return true;
}
static void sensor(void *ctx, const struct nape_input_event *e) {
    assert(e->kind==NAPE_MOTION && nt_motion(ctx,e->x,e->y));
}
int main(void) {
    struct nape_input_config cfg={0};
    for(unsigned i=0;i<NAPE_PROFILES;++i){
        cfg.profile[i].report_hz=1000;
        cfg.profile[i].layer[0].dpi=1000;
        cfg.profile[i].layer[0].motion=NAPE_POINTER;
    }
    for(kind=1;kind<=3;++kind){
        struct nt_demo demo={0};
        struct nt_touch actual={0};
        available=0;
        for(tick=0;tick<900;tick++)
            nt_demo_step(&demo,&actual,tick,0,0,false,true);
        assert(available==(kind==1?96:128));
        for(int orientation=1;orientation<=4;orientation++){
            struct nape_input engine;
            cfg.profile[0].layer[0].orientation=orientation;
            assert(nape_input_init(&engine,&cfg,0,sensor,&actual));
            nt_reset(&actual);
            read_index=0;
            unsigned release=(kind==1?48:64)*8;
            for(tick=0;tick<900;tick++){
                unsigned state=tick<release?NT_BUTTON04:0;
                unsigned change=tick==0 || tick==release?NT_BUTTON04:0;
                assert(nt_edges(&actual,state,change,true)==0);
                if(tick<release && tick%8==0){
                    int move=kind==3 || (kind==1 && tick>=192)?8:-8;
                    int x=orientation==1?move:orientation==3?-move:0;
                    int y=orientation==4?move:orientation==2?-move:0;
                    nape_input_motion(&engine,x,y);
                }
                nt_tick(&actual,tick,compare);
            }
            assert(!actual.held && !actual.closing && read_index==available);
            assert(!nt_motion(&actual,1,0));
        }
        printf("合格　固定試験%uと04の押下確定後の合成入力を比較。4方向の本体向きで各%u報の全バイト・時刻・通常復帰が一致。\n",kind,available);
    }
}
