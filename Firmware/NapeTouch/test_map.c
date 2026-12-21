#include "nt_map.h"
#include "nt_packet.h"
#include <assert.h>
#include <stdio.h>

_Static_assert(NT_FINGERS == 4, "4指版の試験です");
static struct nt_touch four;
static struct nt_map map;
static uint8_t stable;
static uint16_t code[64];
static bool down[64];
static unsigned outputs, pairs, fours, empties;
static uint8_t last[NT_FRAME_LEN];
static size_t last_size;
static bool reference;

static void record(uint16_t action, bool pressed) {
    assert(action && outputs < 64);
    code[outputs] = action;
    down[outputs++] = pressed;
}

static bool packet(const uint8_t *p, size_t n) {
    assert(p[0] == 2 && p[8] == 0x31 && !p[1] && !p[2] && !p[3]);
    if (reference) {
        assert(last_size == n && !memcmp(last, p, n));
        last_size = 0;
        return true;
    }
    if (n == 12) ++empties;
    else if (n == 30) ++pairs;
    else { assert(n == 48); ++fours; }
    memcpy(last, p, n);
    last_size = n;
    return true;
}

static void reset(void) {
    map = (struct nt_map){.cfg = {.version=1, .actions = {[3] = {.kind=4}}}};
    nt_reset(&four);
    stable = 0;
    outputs = pairs = fours = empties = 0;
    last_size = 0;
}

static uint8_t edges(uint8_t now, uint8_t raw, bool ready) {
    uint8_t diff = now ^ stable;
    stable = now;
    return nt_map_buttons(&map, &four, now, raw, diff, ready, record);
}

static void press(uint8_t mask) { assert(!edges(mask, mask, true)); }
static bool move(int32_t x, int32_t y) { return nt_map_motion(&map, &four, 1, &x, &y); }

static void tick(unsigned ms) {
    nt_tick(&four, ms, packet);
    nt_scroll_tick(&map.pair, ms, packet);
}

// 旧04と新規の振り分けを同時に通し、毎ミリ秒、接点バイト列と送信タイミングを比較。
static void legacy(void) {
    for (int axis=0; axis<2; ++axis) for (int sign=-1; sign<=1; sign+=2)
        for (int reverse=0; reverse<2; ++reverse) {
            reset();
            map.cfg.flags = 3;
            struct nt_touch old = {0};
            for (unsigned ms=0; ms<700; ++ms) {
                uint8_t mask = ms<512 ? NT_BUTTON04 : 0;
                nt_edges(&old, mask, mask^stable, true);
                press(mask);
                if (mask && !(ms%8)) {
                    int d = sign * (reverse && ms>=256 ? -8 : 8);
                    int x = axis ? 0 : d, y = axis ? d : 0;
                    assert(move(x,y) && nt_motion(&old,x,y));
                }
                tick(ms);
                reference = true;
                nt_tick(&old,ms,packet);
                reference = false;
                assert(!last_size);
            }
            assert(fours>120 && empties==1 && !pairs && !outputs && !move(1,2));
        }
}

static void buttons(void) {
    reset();
    assert(edges(0x77,0x77,true)==0x77);
    assert(edges(0,0,true)==0x77 && !outputs);
    assert(!nt_map_ring(&map,-1,record) && !nt_map_ring(&map,1,record));
    map.cfg.actions[0]=(struct nt_action){1,3,0,0};
    map.cfg.actions[1]=(struct nt_action){2,44,9,0};
    map.cfg.actions[4]=(struct nt_action){3,0,0,0};
    map.cfg.actions[6]=(struct nt_action){1,4,0,0};
    map.cfg.actions[7]=(struct nt_action){1,11,0,0};
    map.cfg.actions[8]=(struct nt_action){2,115,255,0};
    assert(edges(0x57,0x57,true)==4);
    assert(!move(3,2) && outputs==3 && code[0]==3 && code[1]==0x84ac && code[2]==4);
    assert(edges(0,0,true)==4 && outputs==6);
    for(int i=0;i<3;i++) assert(down[i] && !down[i+3] && code[i]==code[i+3]);
    assert(!nt_map_ring(&map,0,record));
    assert(nt_map_ring(&map,-1,record) && nt_map_ring(&map,1,record));
    assert(outputs==10 && code[6]==11 && code[7]==11 && code[8]==0xfff3 && code[9]==0xfff3);
    assert(down[6] && !down[7] && down[8] && !down[9]);
    press(3);
    nt_map_clear(&map,record);
    nt_map_clear(&map,record);
    assert(outputs==14 && code[12]==3 && !down[12] && code[13]==0x84ac && !down[13]);
    assert(map.cfg.actions[0].kind==1 && map.cfg.actions[3].kind==4);
}

static void scroll(void) {
    for(unsigned reverse=0;reverse<4;reverse++) {
        reset();
        map.cfg.actions[0].kind=5;
        map.cfg.flags=4|reverse;
        map.cfg.angle=90;
        int32_t x=-2, y=3;
        assert(!nt_map_motion(&map,&four,2,&x,&y) && x==-2 && y==3);
        assert(!edges(0,1,true) && move(4,7));
        press(1);
        assert(move(3,2));
        for(unsigned t=0;t<24;t++) tick(t);
        assert(map.pair.x==((reverse&1)?10:-10) && map.pair.y==((reverse&2)?-15:15));
        press(0);
        for(unsigned t=24;t<48;t++) tick(t);
        assert(!nt_scroll_busy(&map.pair) && pairs && !fours && empties==1 && !outputs);
        assert(!move(1,2));
    }
}

static void contention(void) {
    for(int first=1;first<=8;first+=7) {
        reset();
        map.cfg.actions[0].kind=5;
        press(first);
        assert(move(8,0));
        press(9);
        assert(move(8,0));
        for(unsigned t=0;t<16;t++) tick(t);
        assert((first==1) ? (pairs && !fours) : (fours && !pairs));
        press(9^first);
        assert(move(8,0));
        for(unsigned t=16;t<72;t++) tick(t);
        assert((first==1) ? !fours : !pairs);
        press(0);
        assert(empties==1 && !map.owner && !map.consumed && !move(1,2));
        press(first);
        assert(move(8,0) && move(8,0));
        for(unsigned t=72;t<84;t++) tick(t);
        press(9^first);
        assert(move(8,0) && move(8,0));
        for(unsigned t=84;t<144;t++) tick(t);
        assert(empties==2 && ((first==1) ? !fours : !pairs));
        press(0);
        assert(!move(1,0) && !outputs);
    }
}

static void disconnect(void) {
    for(uint8_t bit=1;bit<=8;bit+=7) {
        reset();
        map.cfg.actions[0].kind=5;
        assert(!edges(bit,bit,false) && move(10,0));
        press(bit);
        assert(move(10,0));
        tick(0);
        press(0);
        assert(!pairs && !fours && !move(10,0));
        press(bit);
        assert(move(8,0) && move(8,0));
        tick(4);
        assert(pairs+fours==1);
        assert(!edges(bit,bit,false));
        press(bit);
        assert(move(8,0) && move(8,0));
        tick(8);
        assert(pairs+fours==1 && !empties);
        press(0);
        assert(!four.held && !four.closing && !nt_scroll_busy(&map.pair));
        assert(!move(8,0));
        press(bit);
        assert(move(8,0) && move(8,0));
        tick(12);
        assert(pairs+fours==2);
    }
}

int main(void) {
    legacy();
    buttons();
    scroll();
    contention();
    disconnect();
    puts("合格　04旧版との全報告比較、マウス・修飾キー・小丸・ダイヤル、2指斜め、設置角と軸反転、競合・切断・再押下。");
    return 0;
}
