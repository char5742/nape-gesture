// 全データは試験内で生成する。物理機器とUSBへのアクセスはない。
#define nape_runtime_is_recovery nt_stub_recovery
#include "store.inc"
#undef nape_runtime_is_recovery
static bool recovery_held;
bool nape_runtime_is_recovery(void) { return recovery_held; }
#include <errno.h>
#include <stdatomic.h>
#define NT_COMPAT
#define NT_USB_HOST_TEST
#define NT_FINGERS 4
#define NT_STORAGE_HOST_TEST
#include "test_usb/stub.h"
struct usb_desc_header { uint16_t idVendor,idProduct; uint8_t iSerialNumber; };
#define usb_device_descriptor usb_desc_header
#define sys_cpu_to_le16(n) (n)
static bool nt_usb_enabled(void) { return false; }
void nt_report_totals(uint8_t out[16]) { memset(out,0,16); }
struct usb_desc_header __usb_descriptor_start[1];
atomic_t nt_last_reason;
static uint32_t clock_ms;
static unsigned wakes;
void nape_maintenance_wake(void) { ++wakes; }
uint32_t k_uptime_get_32(void) { return clock_ms; }
static uint32_t k_cycle_get_32(void) { return 42; }
static void k_msleep(int ms) { clock_ms+=ms; }
#define atomic_cas(a,b,c) atomic_compare_exchange_strong((a), &(int){b}, (c))
static int usb_disable(void) { return 0; }
static int usb_dc_detach(void) { return 0; }
static int reconnect(void) { return 0; }
void nape_runtime_start(void) { assert(false); }
void nape_runtime_recovery(void) { recovery_held=true; }
static void indicator_recovery(void) { assert(recovery_held); }
#include "nt_compat.h"

static void boot(bool recovery, bool expected) {
    recovery_held=recovery;
    service_boot();
    __usb_descriptor_start[0]=(struct usb_desc_header){0x05ac,0x0265,3};
    assert(nt_use_control(service_storage_state()==OWNED,recovery,true,0)==expected);
    assert(__usb_descriptor_start[0].idVendor==(expected?0x05ac:0x3434));
    assert(__usb_descriptor_start[0].idProduct==(expected?0x0265:0x0440));
}
static void simulate_update(const char *path) {
    static uint8_t image[OTA_LEN],preserved[USER_LEN],hash[32];
    FILE *in=fopen(path,"rb");
    assert(in);
    size_t size=fread(image,1,sizeof image,in);
    assert(size>=SECTOR && fgetc(in)==EOF && !ferror(in));
    fclose(in);
    memcpy(preserved,flash+USER_BASE,USER_LEN);
    struct tc_sha256_state_struct s;
    tc_sha256_init(&s);
    tc_sha256_update(&s,image,size);
    tc_sha256_final(hash,&s);
    assert(recovery_held && service_storage_state()==OWNED);
    assert(call(FW_BEGIN,size,hash,32).status==OK);
    for(unsigned i=0;i<size;i+=48) {
        uint8_t n=size-i<48?size-i:48;
        assert(call(FW_DATA,i,image+i,n).status==OK);
    }
    assert(call(FW_CHECK,0,NULL,0).status==OK);
    assert(call(FW_ACTIVATE,0,NULL,0).status==OK);
    assert(!memcmp(image,flash+OTA_BASE,size));
    assert(!memcmp(preserved,flash+USER_BASE,USER_LEN));
    printf("合格　模擬復旧起動から%zuバイトを更新。全体照合と有効化後の模擬設定領域の完全一致を確認。\n",size);
}
static void switch_to_maintenance(void) {
    assert(!recovery_held && nt_compat_running && service_storage_state()==OWNED);
    uint8_t frame[17]={0xf2,1,'N','T','M','1',1,2,3,4,5,6,7,8};
    uint8_t *packet=frame;
    int32_t length=sizeof frame;
    struct usb_setup_packet setup={.wValue=0x3f2,.wLength=17};
    assert(nt_confirm(NULL,&setup,&length,&packet)==0);
    assert(nt_inspect(NULL,&setup,&length,&packet)==0 && length==17 && packet[1]==0x81);
    memcpy(frame,packet,17);
    frame[1]=2;
    packet=frame;
    assert(nt_confirm(NULL,&setup,&length,&packet)==0);
    const struct hid_ops restore_ops={0};
    const uint8_t dummy[25]={0};
    assert(wakes==1 && nt_switch_usb(true,dummy,&restore_ops,reconnect)==1);
    assert(recovery_held && !nt_compat_running && service_storage_state()==OWNED);
    puts("合格　初期化せず通常接続から明示要求で保守USBへ切替");
}
int main(int argc,char **argv) {
    memset(flash,255,sizeof flash);
    for(unsigned i=0;i<USER_LEN;i++) flash[USER_BASE+i]=(uint8_t)(i*7+3);
    boot(false,false);
    assert(service_storage_state()==PROTECTED);
    for(unsigned i=0;i<USER_LEN;i+=48) {
        uint8_t n=USER_LEN-i<48?USER_LEN-i:48;
        struct packet response=call(READ_USER,i,&n,1);
        assert(response.status==OK && response.len==n);
        memcpy(snapshot+i,response.data,n);
    }
    struct packet digest=call(SNAPSHOT_HASH,0,NULL,0);
    assert(digest.status==OK && !memcmp(snapshot,flash+USER_BASE,USER_LEN));
    assert(call(ADOPT,0,digest.data,32).status==OK);
    assert(service_storage_state()==OWNED && !nt_compat_running);
    struct nape_config c;
    nape_config_load(&c);
    c.input.profile[0].report_hz=1000;
    uint8_t wire[NAPE_CONFIG_SIZE];
    nape_config_encode(wire,&c);
    stage(wire,false);
    assert(call(0x34,0,NULL,0).status==OK && !nt_compat_running);
    boot(false,true);
    assert(nape_config_load(&c) && c.input.profile[0].report_hz==1000);
    switch_to_maintenance();
    if(argc==2) {
        simulate_update(argv[1]);
        boot(false,true);
        assert(nape_config_load(&c) && c.input.profile[0].report_hz==1000);
    }
    boot(true,false);
    assert(call(RESTORE_BEGIN,0,digest.data,32).status==OK);
    for(unsigned i=0;i<USER_LEN;i+=48) {
        uint8_t n=USER_LEN-i<48?USER_LEN-i:48;
        assert(call(RESTORE_DATA,i,snapshot+i,n).status==OK);
    }
    assert(call(RESTORE_END,0,NULL,0).status==OK);
    assert(!memcmp(snapshot,flash+USER_BASE,USER_LEN));
    boot(false,false);
    assert(service_storage_state()==RESTORED);
    puts("合格　模擬45,056バイトの退避・初期化・設定保存・次回互換起動・復旧起動・全量復元・保守起動");
}
