#include "nt_settings.h"
#include "nt_store.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

/* 実機の記憶領域には接続しない。保存中に発生する割込みもここで模擬する。 */
static uint8_t disk[40], request[64], reply[64];
static uint32_t generation;
static unsigned writes;
static bool unreadable, interrupt;
static enum { OK, FAIL, BIT_ERROR, WRONG_GEN, LOST_READ, LOST_ACK } fault;

static uint32_t crc(const uint8_t *p)
{
    uint32_t n=UINT32_MAX;
    for (int i=0;i<59;i++) {
        for (unsigned j=0;j<8;j++) {
            unsigned bit=(n^(p[i]>>j))&1u;
            n>>=1;
            if (bit) n^=0xedb88320u;
        }
    }
    return ~n;
}
static void seal(void)
{
    uint32_t sum=crc(request+1);
    for (int i=0;i<4;i++) request[60+i]=(uint8_t)(sum>>(i*8));
}
static void read_status(unsigned status, uint32_t gen)
{
    assert(nt_settings_get(reply)==0);
    assert(reply[0]==0xe5 && !memcmp(reply+1,"NGL1",4) && reply[5]==status);
    assert(!memcmp(reply+6,(uint8_t[3]){0},3) && !memcmp(reply+53,(uint8_t[7]){0},7));
    uint32_t sum=crc(reply+1);
    for (int i=0;i<4;i++) {
        assert(reply[9+i]==(uint8_t)(gen>>(8*i)));
        assert(reply[60+i]==(uint8_t)(sum>>(8*i)));
    }
}
static void prepare(void)
{
    read_status(0,generation);
    memcpy(request,reply,sizeof request);
    request[5]=0x51;
    request[14]^=1;
    seal();
}
bool nt_store_load(uint8_t out[40],uint32_t *gen)
{
    if (unreadable) return false;
    *gen=generation;
    memcpy(out,disk,sizeof disk);
    return true;
}
bool nt_store_save(const uint8_t data[40],uint32_t expected)
{
    assert(expected==generation && generation!=UINT32_MAX);
    writes++;
    if (interrupt) {
        read_status(1,generation);
        assert(reply[14]!=data[1] && nt_settings_pending());
        assert(nt_settings_put(request)==-EBUSY);
        nt_settings_process(true);
        nt_settings_cancel();
        assert(nt_settings_pending());
    }
    if (fault==FAIL) return false;
    memcpy(disk,data,sizeof disk);
    generation++;
    if (fault==BIT_ERROR) disk[0]^=1;
    if (fault==WRONG_GEN) generation++;
    if (fault==LOST_READ) unreadable=true;
    return fault!=LOST_ACK;
}
static void reset(void)
{
    fault=OK;
    unreadable=interrupt=false;
    generation=writes=0;
    memset(disk,0xff,sizeof disk);
    nt_settings_init();
}
static void expect_initial(void)
{
    const struct nt_settings original={.version=1,.actions={[3]={.kind=4}}};
    struct nt_settings active;
    nt_settings_copy(&active);
    assert(!memcmp(&active,&original,sizeof active));
}
static void invalid(unsigned pos,uint8_t value)
{
    prepare();
    request[pos+1]=value;
    seal();
    assert(nt_settings_put(request)==-ENOTSUP && !nt_settings_pending());
}
static void reject_malformed(void)
{
    reset();
    read_status(0,0);
    /* 初期応答を独立に計算したIEEE CRC32と照合。 */
    assert(crc(reply+1)==0x44aa63e8u);
    assert(nt_settings_put(NULL)<0 && nt_settings_get(NULL)<0);
    for (unsigned i=0;i<512;i++) {
        prepare();
        request[i/8]^=(uint8_t)(1u<<(i%8));
        assert(nt_settings_put(request)<0 && !nt_settings_pending());
    }
    invalid(0,0); invalid(4,0); invalid(12,2); invalid(13,8);
    invalid(14,1);
    for (unsigned i=5;i<=7;i++) invalid(i,1);
    for (unsigned i=52;i<=58;i++) invalid(i,1);
    for (unsigned i=16;i<52;i+=4) {
        invalid(i,6); invalid(i+1,1); invalid(i+2,1); invalid(i+3,1);
    }
    invalid(44,4); invalid(48,5);
    prepare();
    request[14]=4; request[15]=104; request[16]=1;
    seal();
    assert(nt_settings_put(request)<0);
    for (int kind=1;kind<=2;kind++)
        for (int high=0;high<=1;high++) {
            prepare();
            request[17]=(uint8_t)kind;
            request[18]=(uint8_t)(kind==1 ? (high?13:0) : (high?116:3));
            seal();
            assert(nt_settings_put(request)<0);
        }
    prepare();
    request[17]=1; request[18]=1; request[19]=1;
    seal();
    assert(nt_settings_put(request)<0 && !writes);
    expect_initial();
}
static void lifecycle(void)
{
    reset();
    prepare();
    nt_settings_cancel();
    assert(nt_settings_put(request)<0);
    read_status(4,0);
    assert(nt_settings_put(request)<0);
    read_status(4,0);
    prepare();
    assert(!nt_settings_put(request) && nt_settings_pending());
    nt_settings_cancel();
    nt_settings_process(true);
    assert(!writes && !nt_settings_pending());
    prepare();
    assert(!nt_settings_put(request));
    nt_settings_process(false);
    read_status(3,0);
    nt_settings_process(true);
    assert(!writes && !nt_settings_pending());
    prepare();
    request[14]=7; request[15]=103; request[16]=1;
    memcpy(request+17,(uint8_t[36]){
        1,1,0,0, 1,12,0,0, 2,4,255,0, 4,0,0,0, 5,0,0,0,
        0,0,0,0, 3,0,0,0, 2,115,0,0, 1,5,0,0
    },36);
    seal();
    assert(!nt_settings_put(request));
    read_status(1,0);
    expect_initial();
    assert(!writes);
    interrupt=true;
    nt_settings_process(true);
    assert(writes==1 && !nt_settings_pending());
    read_status(0,1);
    assert(!memcmp(reply+13,request+13,40));
    assert(nt_settings_put(request)<0);
    read_status(4,1);
    nt_settings_init();
    struct nt_settings saved;
    nt_settings_copy(&saved);
    assert(saved.angle==359 && saved.flags==7 && !memcmp(saved.actions,request+17,36));
    read_status(0,1);
    memcpy(request,reply,64);
    request[5]=0x51;
    seal();
    assert(!nt_settings_put(request) && !nt_settings_pending());
    nt_settings_process(true);
    assert(writes==1 && generation==1);
    assert(nt_settings_put(request)<0);
    read_status(4,1);
    generation=UINT32_MAX;
    nt_settings_init();
    read_status(2,UINT32_MAX);
    assert(nt_settings_put(request)<0 && writes==1);
}
static void faults(void)
{
    reset();
    prepare();
    fault=LOST_ACK;
    assert(!nt_settings_put(request));
    nt_settings_process(true);
    read_status(2,1);
    assert(!memcmp(reply+13,request+13,40) && nt_settings_put(request)<0 && writes==1);
    nt_settings_init();
    read_status(0,1);
    assert(!memcmp(reply+13,request+13,40));
    for (int i=FAIL;i<=LOST_READ;i++) {
        reset();
        prepare();
        fault=i;
        assert(!nt_settings_put(request));
        nt_settings_process(true);
        read_status(2,0);
        nt_settings_cancel();
        assert(nt_settings_put(request)<0 && !nt_settings_pending());
        read_status(2,0);
        expect_initial();
        assert(writes==1);
    }
    for (int i=0;i<2;i++) {
        reset();
        prepare();
        unreadable=i==0;
        generation=1;
        nt_settings_init();
        struct nt_settings active;
        nt_settings_copy(&active);
        assert(!memcmp(&active,&(struct nt_settings){.version=1},sizeof active));
        read_status(2,0);
        assert(nt_settings_put(request)<0 && !writes);
    }
}
int main(void)
{
    reject_malformed();
    lifecycle();
    faults();
    puts("設定の模擬試験合格　E5の全512単一ビット反転、範囲検査、世代、切断、使用中、割込、保存後照合、破損時の保存拒否");
    return 0;
}
