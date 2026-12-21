#include <assert.h>
#include <stdio.h>
#include "nt_demo.h"
#include "nt_packet.h"
static int direction=-1;
static int command,steps,near,ends,empties,last,far,stall;
int nt_take_demo(bool ready) {int n=command;command=0;return ready?n:0;}
bool nt_usb_send(const uint8_t *p,size_t n) {
    if(stall) return false;
    assert(p[0]==2 && p[8]==0x31 && p[1]==0);
    if(n==12){++empties;return true;}
    assert(n==48);
    for(int i=0;i<4;i++){
        const uint8_t *q=p+12+9*i;
        int pos=(((q[0]+256*q[1]+4096)&8191)-4096)+960-i*640;
        assert((q[8]&31)==i+1 && pos*direction>=0 && pos*direction<=2560);
        if(i)assert(last==pos);
        else {last=pos;if(pos*direction>far*direction)far=pos;}
    }
    ++steps;
    if((p[15]>>5)==3)++near;
    if((p[15]>>5)==7)++ends;
    return true;
}
int main(void){
    struct nt_demo d={0};struct nt_touch real={0};
    for(int i=0;i<10000;i++)nt_demo_step(&d,&real,i,0,0,false,true);
    for(int i=-2;i<=255;i++){
        command=i;
        nt_demo_step(&d,&real,0,0,0,i>=1 && i<=3,true);
    }
    assert(!steps && !d.kind);
    for(int i=1;i<=3;i++){
        direction=i==3?1:-1;command=i;far=0;
        for(unsigned ms=0;ms<1900;ms++){
            if(ms==50)command=i==1?2:1;
            nt_demo_step(&d,&real,UINT32_MAX-100+ms,0,0,false,true);
        }
        assert(!d.kind && near==i && ends==i && empties==i);
        assert(far==(i==1?-960:direction*2560) && last==(i==1?0:direction*2560));
    }
    direction=-1;int total=steps;
    command=1;nt_demo_step(&d,&real,0,0,0,false,false);
    command=2;nt_demo_step(&d,&real,0,8,8,false,true);
    assert(!d.kind && total==steps);
    command=2;
    for(unsigned i=0;i<500;i++)nt_demo_step(&d,&real,i,0,0,i==70,true);
    assert(!d.kind && last>-960 && near==4 && ends==4 && empties==4);
    command=2;stall=1;
    for(unsigned i=0;i<2500;i++)nt_demo_step(&d,&real,i,0,0,false,true);
    assert(!d.kind && ends==4);
    stall=0;command=1;
    for(unsigned i=0;i<200;i++)nt_demo_step(&d,&real,i,0,0,false,i!=51);
    assert(!d.kind && ends==4 && near==5);
    puts("合格　明示試験の固定取消・左移動・右戻し、無要求、未有効、連打、物理操作の優先、切断、送信停止、時刻周回。OSへの入力なし");
}
