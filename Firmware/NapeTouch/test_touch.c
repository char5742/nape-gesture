#include "nt_touch.h"
#include "nt_packet.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static struct nt_touch t;
static int x, y, state, sent, busy, lifted, empty;
static uint32_t now;
static int signed13(unsigned v) { return (int)((v & 8191u) ^ 4096u) - 4096; }

// バイト列だけから接点と状態を復元する。接近と接地、離指の誤認を許さない。
static bool decode(const uint8_t *p, size_t n) {
    if (busy) { --busy; return false; }
    assert((n == (NT_FINGERS==4 ? 48 : 39) || n == 12) && p[0]==2 && p[8]==0x31);
    assert((p[9]+p[10]*256+p[11]*65536)==(int)((now*8u+4u)&0xffffffu));
    for (int i=1;i<=6;++i) assert(!p[i]);
    ++sent;
    if (n==12) {
        assert(p[7]==0 && state==7);
        state=0;
        ++empty;
        return true;
    }
    assert(p[7]==1 && state!=7);
    int next=p[15]>>5, cx=0, cy=0;
    assert((!state && next==3) || (state==3 && next==4) || (state==4 && (next==4 || next==7)));
    for(int i=0;i<NT_FINGERS;++i) {
        const uint8_t *c=p+12+i*9;
        int px=signed13(c[0]+256u*c[1]);
        int py=-signed13((c[1]>>5)+8u*c[2]+2048u*c[3]);
        assert((c[8]&31)==i+1 && (c[3]>>5)==next);
        assert(((c[3]>>2)&7)==i+2 && (c[7]!=0)==(next!=7));
        if(!i) {cx=px+960;cy=py;}
        assert(px==cx-960+i*(NT_FINGERS==4?640:960) && py==cy);
    }
    if (!state || state==3) assert(!cx && !cy);
    else assert(abs(x-cx)<=60 && abs(y-cy)<=60);
    assert(abs(cx)<=2600 && abs(cy)<=2200 && (!cx || !cy));
    x=cx; y=cy; state=next;
    if(next==7) ++lifted;
    return true;
}
static void poll_ms(int ms) {
    while(ms--) { now++; nt_tick(&t,now,decode); }
}
static void down(void) { assert(!nt_edges(&t,8,8,true)); }
static void up(void) { assert(!nt_edges(&t,0,8,true)); }
static void move(int a, int b) { assert(nt_motion(&t,a,b)); }
static void finish(void) {
    int e = empty;
    up();
    assert(!nt_motion(&t,1,1));
    poll_ms(220);
    assert(!state && empty==e+1 && empty==lifted);
}
int main(void) {
    now=UINT32_MAX-8;
    nt_reset(&t);
    for (int i=0;i<128;++i) {
        assert(nt_edges(&t,i,i,false)==(i & ~8));
        assert(nt_motion(&t,5,8)==!!(i&8));
        assert(nt_edges(&t,0,i,true)==(i & ~8));
        assert(!nt_motion(&t,5,8));
        assert(nt_edges(&t,i,i,true)==(i & ~8));
        assert(nt_edges(&t,0,i,true)==(i & ~8));
    }
    assert(!nt_edges(&t,8,8,false) && t.reason==NT_NOT_READY);
    move(9,0);move(100,0);poll_ms(15);
    assert(!nt_edges(&t,8,0,true));move(15,0);move(30,0);poll_ms(20);
    assert(!sent && t.blocked);up();poll_ms(20);
    down();move(20,0);move(40,0);busy=6;poll_ms(6);up();poll_ms(30);
    assert(t.reason==NT_CONGESTED && !sent);
    assert(!nt_motion(&t,4,0) && !nt_edges(&t,0,8,true));
    down();move(3,3);poll_ms(8);up();
    down();for(int i=0;i<128;++i) move(3,3);
    move(100,0);poll_ms(10);up();poll_ms(20);assert(sent==0);
    puts("合格　04専用・未有効・途中有効・送信待ち解放で漏れなし。通常入力と他ボタン通過、同量128標本保留");
    for(int sign=-1;sign<=1;sign+=2) for(int vertical=0;vertical<=1;++vertical) {
        down();move(3*sign,3*sign);poll_ms(3);
        int before=sent;
        for(int i=0;i<10;i++) {move(2*sign,2*sign);poll_ms(3);}
        assert(sent==before);
        move(vertical?0:sign*11,vertical?sign*11:0);
        poll_ms(30);
        assert(state==4 && (vertical ? y : x)==34*sign*5);
        int old=sent;
        poll_ms(100);assert(sent==old+25 && (vertical ? y : x)==34*sign*5);
        move(vertical?1000:0,vertical?0:1000);poll_ms(5);
        assert((vertical ? y : x)==34*sign*5);
        finish();assert((vertical ? y : x)==34*sign*5);
    }
    puts("合格　斜めから左右上下・初動の追いつき・軸維持・100ms静止中25報・離指と空報");
    down();move(-3,3);move(-861,361);poll_ms(200);assert(x==-2600);
    move(1,0);poll_ms(5);assert(x==-2595);finish();assert(x==0);
    down();move(0,-1);move(-4,1);move(-488,60);poll_ms(200);assert(x==-2460);
    move(520,0);poll_ms(180);finish();assert(x==140);
    puts("合格　実測の始点と合計から構成した合成2経路・端での反転・原点復帰・原点通過");
    down();move(5,0);move(10,1);busy=10;poll_ms(10);assert(!state);
    poll_ms(1);assert(state==3 && !x);poll_ms(4);assert(state==4 && !x);poll_ms(10);assert(x==75);
    up();busy=8;poll_ms(8);assert(state==4);
    down();move(-5,0);move(-7,0);poll_ms(20);assert(state==4 && x==-60);
    finish();
    down();move(9,0);move(9,1);poll_ms(15);nt_interrupt(&t);poll_ms(40);assert(!state && x==0);move(10,0);up();
    down();move(-8,0);move(-9,0);poll_ms(18);assert(x==-85);
    nt_offline(&t);
    state=0;
    assert(!nt_edges(&t,8,0,true) && nt_motion(&t,-100,0) && t.reason==NT_INTERRUPTED);
    int prior=sent;
    poll_ms(30);assert(sent==prior);
    assert(!nt_edges(&t,0,8,true));
    down();move(0,4);move(0,5);poll_ms(20);assert(y==45);finish();
    puts("合格　送信待ち・再押下・中断・切断再接続・時計周回と再開");
    printf("検査済み %d報、離指 %d件、空 %d件。実機への送信なし。\n",sent,lifted,empty);
}
