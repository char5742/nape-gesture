#include "nt_settings.h"
#include "nt_store.h"
#include <errno.h>
#include <string.h>

/* 排他区間で扱うのは設定のコピーと状態遷移のみ。記憶領域の操作中も
 * USB割込から、それまでの確定値と保存中の状態を読み出せる。 */
#ifdef NT_USB_HOST_TEST
#include <stdatomic.h>
typedef int lock_key;
static atomic_flag guard = ATOMIC_FLAG_INIT;
static lock_key enter(void)
{
    while (atomic_flag_test_and_set(&guard)) {}
    return 0;
}
static void leave(lock_key key) { (void)key; atomic_flag_clear(&guard); }
#else
#include <zephyr/spinlock.h>
typedef k_spinlock_key_t lock_key;
static struct k_spinlock guard;
static lock_key enter(void) { return k_spin_lock(&guard); }
static void leave(lock_key key) { k_spin_unlock(&guard,key); }
#endif

enum { READY, SAVING, FAILED, IN_USE, MISMATCH };
static const struct nt_settings initial = {.version=1, .actions={[3]={.kind=4}}};
static struct nt_settings current, staged;
static uint32_t generation;
static uint8_t status = FAILED;
static bool granted, writing;
_Static_assert(sizeof(struct nt_action)==4 && sizeof(struct nt_settings)==40,
               "設定の構造が不正です");

static uint32_t read32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static void write32(uint8_t *p, uint32_t n)
{
    for (unsigned i=0;i<4;i++) p[i]=(uint8_t)(n>>(8*i));
}
static uint32_t checksum(const uint8_t *p)
{
    uint32_t n=UINT32_MAX;
    for (unsigned i=0;i<59;i++) {
        n^=p[i];
        for (unsigned bit=0;bit<8;bit++)
            n=(n>>1)^((n&1u) ? 0xedb88320u : 0);
    }
    return ~n;
}
static void encode(uint8_t *p,const struct nt_settings *s)
{
    p[0]=s->version;
    p[1]=s->flags;
    p[2]=(uint8_t)s->angle;
    p[3]=(uint8_t)(s->angle>>8);
    memcpy(p+4,s->actions,sizeof s->actions);
}
static bool decode(struct nt_settings *s,const uint8_t *p)
{
    s->version=p[0];
    s->flags=p[1];
    s->angle=(uint16_t)(p[2]+256u*p[3]);
    if (s->version!=1 || s->flags>7 || s->angle>=360 || (!(s->flags&4) && s->angle))
        return false;
    memcpy(s->actions,p+4,sizeof s->actions);
    for (unsigned i=0;i<9;i++) {
        const struct nt_action *a=&s->actions[i];
        if (a->reserved || (a->kind!=2 && a->mods)) return false;
        switch (a->kind) {
        case 1: if (!a->code || a->code>12) return false; break;
        case 2: if (a->code<4 || a->code>115) return false; break;
        case 0: case 3: if (a->code) return false; break;
        case 4: case 5: if (i>=7 || a->code) return false; break;
        default: return false;
        }
    }
    return true;
}

void nt_settings_init(void)
{
    uint8_t raw[40];
    uint32_t gen=0;
    struct nt_settings loaded=initial;
    bool ok=nt_store_load(raw,&gen) && (!gen || decode(&loaded,raw));
    lock_key key=enter();
    // 読出し不能時は新しい操作を有効にせず、基板側の元の割当を維持する。
    current=ok ? loaded : (struct nt_settings){.version=1};
    generation=ok ? gen : 0;
    status=ok && gen!=UINT32_MAX ? READY : FAILED;
    granted=writing=false;
    leave(key);
}

void nt_settings_copy(struct nt_settings *out)
{
    lock_key key=enter();
    *out=current;
    leave(key);
}

int nt_settings_get(uint8_t out[64])
{
    if (!out) return -ENOTSUP;
    uint8_t *p=out+1;
    out[0]=0xe5;
    memset(p,0,63);
    memcpy(p,"NGL1",4);
    lock_key key=enter();
    p[4]=status;
    write32(p+8,generation);
    encode(p+12,&current);
    granted=status==READY;
    /* 一時的な拒否を読み出した後は、もう一度正常な照会を求める。 */
    if (status==IN_USE || status==MISMATCH) status=READY;
    leave(key);
    write32(p+59,checksum(p));
    return 0;
}

int nt_settings_put(const uint8_t in[64])
{
    struct nt_settings next;
    const uint8_t *p=in ? in+1 : NULL;
    bool valid=p && in[0]==0xe5 && !memcmp(p,"NGL1",4) && p[4]==0x51 &&
        !p[5] && !p[6] && !p[7] && !memcmp(p+52,(uint8_t[7]){0},7) &&
        read32(p+59)==checksum(p) && decode(&next,p+12);
    lock_key key=enter();
    int rc=0;
    if (status==SAVING) rc=-EBUSY;
    else if (status==FAILED) rc=-EIO;
    else if (!valid) rc=-ENOTSUP;
    else if (!granted || read32(p+8)!=generation) {
        status=MISMATCH;
        rc=-EAGAIN;
    } else if (memcmp(&next,&current,sizeof current)) {
        staged=next;
        status=SAVING;
    }
    granted=false;
    leave(key);
    return rc;
}

bool nt_settings_pending(void)
{
    lock_key key=enter();
    bool pending=status==SAVING;
    leave(key);
    return pending;
}

void nt_settings_cancel(void)
{
    lock_key key=enter();
    granted=false;
    /* 書込み開始後は中断せず、再読込照合で記憶領域と稼働値を一致させる。 */
    if (!writing && status!=FAILED) status=READY;
    leave(key);
}

void nt_settings_process(bool idle)
{
    lock_key key=enter();
    if (status!=SAVING || writing || !idle) {
        if (status==SAVING && !writing && !idle) status=IN_USE;
        leave(key);
        return;
    }
    writing=true;
    uint32_t expected=generation;
    struct nt_settings next=staged;
    leave(key);

    uint8_t raw[40],verified[40];
    uint32_t actual=0;
    encode(raw,&next);
    /* 確定印の後に通信が途切れる場合も必ず読み直す。確定済みなら次回起動と
     * 同じ値を採用するが、保存経路の異常は隠さず以後の追記を拒否する。 */
    bool saved=nt_store_save(raw,expected);
    bool ok=nt_store_load(verified,&actual) && actual==expected+1 &&
            !memcmp(raw,verified,sizeof raw);
    key=enter();
    if (ok) {
        current=next;
        generation=actual;
    }
    writing=false;
    status=saved && ok && actual!=UINT32_MAX ? READY : FAILED;
    leave(key);
}
