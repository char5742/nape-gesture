// 実際の端点割当・制御分配・割込み分配・書き込みを使い、周辺ハードだけを置き換える。
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include <stdatomic.h>
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <string.h>
#include "nt_touch.h"
#include "nt_packet.h"
#define NT_STUB_H
#define NT_USB_HOST_TEST
#define CONFIG_HID_INTERRUPT_EP_MPS 64
#define CONFIG_ENABLE_HID_INT_OUT_EP 1
#define DW_USB_MAX_PACKET_SIZE 64
#define USB_EP_DIR_IN 128
#define USB_EP_DIR_IS_IN(v) ((v)&128)
#define USB_EP_DIR_IS_OUT(v) (!USB_EP_DIR_IS_IN(v))
#define USB_EP_GET_IDX(v) ((v)&127)
#define USB_EP_TRANSFER_TYPE_MASK 3
#define USB_DC_EP_CONTROL 0
#define HID_INT_IN_EP_IDX 0
#define LOG_WRN(...)
#define LOG_ERR(...)
#define LOG_DBG(...)
#define CONTAINER_OF(p,T,m) ((T*)((char *)(p)-offsetof(T,m)))
#define SYS_SLIST_FOR_EACH_CONTAINER(l,v,n) for ((v)=*(l);(v);(v)=(v)->next)
#ifdef NT_COMPAT
#define CONTACT 1
#define NORMAL 2
#else
#define CONTACT 2
#define NORMAL 1
#endif
#define USB_HID_GET_REPORT 1
#define USB_HID_GET_IDLE 2
#define USB_HID_GET_PROTOCOL 3
#define USB_HID_SET_REPORT 9
#define USB_HID_SET_IDLE 10
#define USB_HID_SET_PROTOCOL 11
#define usb_reqtype_is_to_host(s) ((s)->bRequest < 8)
#define hid_on_get_idle(...) (-ENOTSUP)
#define hid_on_set_idle(...) (-ENOTSUP)
#define hid_on_get_protocol(...) (-ENOTSUP)
#define hid_on_set_protocol(...) (-ENOTSUP)
#define hid_on_get_report(...) (-ENOTSUP)
#define hid_on_set_report(...) (-ENOTSUP)
typedef atomic_int atomic_t;
#define atomic_get(a) atomic_load(a)
#define atomic_set(a,v) atomic_store(a,v)
#define atomic_clear(a) atomic_store(a,0)
struct device {void *config, *data;};
struct usb_setup_packet {uint16_t wIndex,wLength,wValue,bRequest;};
struct usb_if_descriptor {uint8_t bInterfaceNumber;};
struct usb_ep_descriptor {uint8_t bEndpointAddress,bmAttributes; uint16_t wMaxPacketSize;};
struct usb_dc_ep_cfg_data {unsigned ep_mps,ep_type,ep_addr;};
struct usb_ep_cfg_data {uint8_t ep_addr;};
struct usb_cfg_data {unsigned num_endpoints; struct usb_ep_cfg_data *endpoint; struct usb_if_descriptor *interface_descriptor;};
struct usb_dev_data {struct device *dev; struct usb_dev_data *next;};
typedef struct usb_dev_data *sys_slist_t;
static sys_slist_t usb_hid_devlist;
enum usb_dc_ep_cb_status_code {USB_DC_EP_DATA_IN,USB_DC_EP_DATA_OUT};
typedef int (*control_cb)(const struct device *,struct usb_setup_packet *,int32_t *,uint8_t **);
struct hid_ops {control_cb get_report,set_report; void (*int_in_ready)(const struct device *),(*int_out_ready)(const struct device *);};
struct hid_device_info {struct usb_dev_data common; const struct hid_ops *ops; bool configured,suspended;};
static struct device devs[3];
static struct hid_device_info infos[3];
static struct usb_if_descriptor iface[3];
static struct usb_cfg_data cfg[3];
static struct usb_ep_cfg_data ep[3][2];
static uint32_t ms;
static int count[3], out, keyboard;
static uint32_t k_uptime_get_32(void) {return ms;}
static int usb_write(uint8_t address,const uint8_t *data,uint32_t n,uint32_t *written) {
    if(address==0x81) assert(n==64);
    else if(address==0x81+NORMAL) assert(n==9 && data[0]==2);
    else assert(address==0x81+CONTACT && (n==NT_FRAME_LEN || n==30 || n==12) && data[0]==2 && data[8]==49);
    ++count[address-0x81];
    *written=n;
    return 0;
}
#include "zephyr.inc"
static const struct device *device_get_binding(const char *name) {assert(!strcmp(name,CONTACT==1 ? "HID_1":"HID_2"));return devs+CONTACT;}
static int usb_hid_init(const struct device *d){assert(d==devs+CONTACT);return 0;}
static void usb_hid_register_device(const struct device *d,const uint8_t *p,size_t n,const struct hid_ops *ops) {
    assert(d==devs+CONTACT && p && n);
    infos[CONTACT].ops=ops;
}
#include "nt_usb.c"
#ifdef NT_COMPAT
struct usb_desc_header {uint16_t idVendor,idProduct; uint8_t iSerialNumber;};
#define usb_device_descriptor usb_desc_header
#define sys_cpu_to_le16(n) (n)
struct usb_desc_header __usb_descriptor_start[]={{0x05ac,0x0265,3}};
atomic_t nt_last_reason;
static int wakes, paused, resumed, disables, reconnects, detach_count, recovering;
static int fail_disable, fail_enable, cancel_at_wait;
static void nape_maintenance_wake(void) {++wakes;}
static void nape_runtime_pause(void) {++paused;}
static void nape_runtime_start(void) {++resumed;}
static void nape_runtime_recovery(void) {++recovering;}
static void indicator_recovery(void) {assert(recovering);}
static int usb_disable(void) {++disables; return fail_disable ? -EIO:0;}
static int usb_dc_detach(void) {++detach_count;return 0;}
static int test_enable(void) {++reconnects; return fail_enable && reconnects==1 ? -EIO:0;}
static uint32_t k_cycle_get_32(void) {return 5783;}
static void k_msleep(int n);
#define atomic_cas(a,b,c) atomic_compare_exchange_strong((a), &(int){b}, (c))
#include "nt_compat.h"
#ifdef NT_LAUNCHER
#include "nt_settings.c"
bool nt_store_load(uint8_t v[40],uint32_t *gen) { (void)v;*gen=0;return true; }
bool nt_store_save(const uint8_t v[40],uint32_t g){ (void)v;(void)g;assert(0);return false; }
#endif
static void k_msleep(int n) {ms+=(uint32_t)n;if(cancel_at_wait) nt_cancel_exchange();}
static int exchange_id(unsigned id, uint8_t *p, int n, bool get) {
    int32_t len=n;
    struct usb_setup_packet q={0,n,0x300+id,get?USB_HID_GET_REPORT:USB_HID_SET_REPORT};
    uint8_t *buf=p;
    int rc=hid_class_handle_req(&q,&len,&buf);
    if(!rc && get) {assert(len==17);memcpy(p,buf,17);}
    return rc;
}
static int exchange(uint8_t *p, int n, bool get) {
    return exchange_id(0xf2,p,n,get);
}
#if NT_FINGERS == 4
#include "nt_demo.h"
static void offer_demo(uint8_t p[17], uint8_t action) {
    const uint8_t start[17]={0xf3,1,'N','T','D',action,1,2,3,4,5,6,7,8};
    memcpy(p,start,17);
    assert(!exchange_id(0xf3,p,17,false));
    assert(!nt_take_demo(true));
    assert(!exchange_id(0xf3,p,17,true));
    assert(p[0]==0xf3 && p[1]==0x81 && !memcmp(p+2,start+2,12));
    assert(!nt_take_demo(true));
    p[1]=2;
}
static void demo_tests(void) {
    uint8_t p[17]={0xf3,1,'N','T','D','4',1};
    assert(!nt_take_demo(true));
    for(int x=0;x<=255;++x) {
        if(x>='1' && x<='3') continue;
#ifdef NT_LAUNCHER
        if(x=='4') continue;
#endif
        p[5]=(uint8_t)x;
        assert(exchange_id(0xf3,p,17,false));
        assert(!nt_take_demo(true));
    }
    p[5]='1';
    assert(exchange_id(0xf2,p,17,false));
    assert(exchange_id(0xf3,p,16,false));
    assert(!exchange_id(0xf3,p,17,false));
    assert(exchange_id(0xf2,p,17,true));
    assert(exchange_id(0xf3,p,17,true));
    for(int i=0;i<17;i++){
        offer_demo(p,'1');
        p[i]^=1;
        assert(exchange_id(0xf3,p,17,false));
        assert(!nt_take_demo(true));
    }
    offer_demo(p,'1');
    p[5]='2';
    assert(exchange_id(0xf3,p,17,false));
    offer_demo(p,'1'); ms+=3000;
    assert(exchange_id(0xf3,p,17,false));
    for(int test=0;test<6;++test){
        offer_demo(p,test>=3?(uint8_t)('1'+test-3):'1');
        assert(!exchange_id(0xf3,p,17,false));
        if(test==0) nt_cancel_exchange();
        if(test==1) ms+=100;
        assert(nt_take_demo(test!=2)==(test<3?0:test-2));
        assert(!nt_take_demo(true));
        assert(exchange_id(0xf3,p,17,false));
        assert(!nt_take_demo(true));
    }
    assert(!wakes && !disables && !paused);
    // 同じ制御分配から実際の4接点処理を通り、Zephyrの送信受理後までを照合する。
    struct nt_demo demo={0};
    struct nt_touch real={0};
    for(int action=0; action<5; ++action){
        int start=count[CONTACT];
        uint8_t before[17],after[17];
        assert(!exchange_id(0xf4,before,17,true) && before[0]==0xf4);
        if(action) {
            offer_demo(p,action==4?'1':(uint8_t)('0'+action));
            assert(!exchange_id(0xf3,p,17,false));
        }
        for(int i=0;i<1700;++i){
            nt_demo_step(&demo,&real,ms++,0,0,action==4 && i==0,true);
            hid_int_in(0x81+CONTACT,USB_DC_EP_DATA_IN);
        }
        assert(!demo.kind && !real.held && !real.closing);
        assert(!exchange_id(0xf4,after,17,true) && after[0]==0xf4);
        if(action>=1 && action<=3) {
            assert((uint8_t)(after[1]-before[1])==count[CONTACT]-start-1);
            assert((uint8_t)(after[5]-before[5])==1 && (uint8_t)(after[13]-before[13])==1);
            assert((uint8_t)(after[9]-before[9])==count[CONTACT]-start);
        } else assert(!memcmp(before,after,17));
        if(action>=1 && action<=3) assert(count[CONTACT]>start+3);
        else assert(count[CONTACT]==start);
        assert(count[NORMAL]==1 && !count[0] && !wakes && !disables);
    }
#ifdef NT_LAUNCHER
    int prior=count[CONTACT];
    offer_demo(p,'4');
    assert(!exchange_id(0xf3,p,17,false));
    for(int i=0;i<1400;++i){
        nt_demo_step(&demo,&real,ms++,0,0,false,true);
        hid_int_in(0x81+CONTACT,USB_DC_EP_DATA_IN);
    }
    assert(!demo.kind && count[CONTACT]-prior==52);
    puts("合格　固定2指試験52報、4指試験、指定外252種の拒否");
#else
    puts("合格　4指の固定試験、指定外253種の拒否");
#endif
}
#endif
static void request(uint8_t p[17]) {
    const uint8_t first[17]={0xf2,1,'N','T','M','1',1,2,3,4,5,6,7,8};
    memcpy(p,first,17);
    assert(!exchange(p,17,false));
    assert(!exchange(p,17,true));
    assert(p[0]==0xf2 && p[1]==0x81 && !memcmp(p+2,first+2,12));
    p[1]=2;
}
static void transition_tests(const struct hid_ops *maint) {
    uint8_t p[17]={0}, previous[17], original[sizeof nt_management_descriptor];
    const uint8_t d[25]={6,0x5d,0xff,9,1,0xa1,1,[24]=0xc0};
    memcpy(original,nt_management_descriptor,sizeof original);
    assert(exchange(p,17,true));
    assert(exchange(p,17,false));
    assert(exchange(p,16,false));
    request(p); memcpy(previous,p,17);
    nt_cancel_exchange();
    request(p);
    assert(exchange(previous,17,false));
    assert(exchange(p,17,false));
    for (int i=0; i<17; ++i) {
        request(p);
        p[i]^=1;
        assert(exchange(p,17,false));
        assert(atomic_get(&nt_exchange)==NT_GATE_IDLE);
    }
    uint8_t start[17]={0xf2,1,'N','T','M','1'};
    assert(exchange(start,17,false)); // 乱数が空
    start[6]=1;
    assert(!exchange(start,17,false));
    start[1]=2;
    assert(exchange(start,17,false)); // 照会を省略
    request(p); assert(exchange(p,17,true)); // 乱数の二重取得
    assert(exchange(p,17,false));
    request(p); ms+=3000;
    assert(exchange(p,17,false));
    request(p); nt_cancel_exchange();
    assert(exchange(p,17,false));
    assert(!wakes && !disables && !paused);
    request(p); assert(!exchange(p,17,false));
    assert(nt_switch_usb(false,d,maint,test_enable)==-EBUSY && !disables);
    request(p); assert(!exchange(p,17,false));
    cancel_at_wait=1;
    assert(nt_switch_usb(true,d,maint,test_enable)==-ECANCELED && !disables);
    cancel_at_wait=0;
    for(int failure=1;failure>=0;--failure){
        fail_disable=failure;
        fail_enable=!failure;
        request(p); assert(!exchange(p,17,false));
        assert(nt_switch_usb(true,d,maint,test_enable)==-EIO);
        assert(nt_compat_running && !recovering && resumed==2-failure);
        assert(!memcmp(original,nt_management_descriptor,sizeof original));
        assert(__usb_descriptor_start[0].idVendor==0x05ac);
        assert(nt_control_ops.set_report==nt_confirm);
        assert(exchange(p,17,false));
        atomic_set(&nt_exchange,NT_GATE_IDLE); // 模擬機器の再起動
    }
    assert(detach_count==1 && reconnects==2);
    fail_enable=0;
    ms=UINT32_MAX-40;
    request(p); ms+=100;assert(!exchange(p,17,false));
    assert(nt_switch_usb(true,d,maint,test_enable)==1);
    assert(!nt_compat_running && recovering==1 && paused==3 && disables==3);
    assert(!memcmp(nt_management_descriptor+sizeof nt_management_descriptor-25,d,25));
    assert(out==0);
    hid_int_out(1,USB_DC_EP_DATA_OUT);
    assert(out==1); // 再登録を行わず、本来の保守コールバックに到達
    assert(nt_control_ops.int_out_ready==maint->int_out_ready && !nt_control_ops.set_report);
    assert(nt_switch_usb(true,d,maint,test_enable)==0 && disables==3);
    assert(exchange(p,17,false));
    assert(__usb_descriptor_start[0].idVendor==0x3434 && __usb_descriptor_start[0].idProduct==0x0440);
    puts("合格　保守切替の3段階照合、古い応答・改変・期限・切断・編集中を拒否。切替失敗時の通常復帰と再送防止。");
}
#endif
static void got(const struct device *d){assert(d==devs);++out;}
static void key(const struct device *d){assert(d==devs+NORMAL);++keyboard;}
int main(void){
    uint32_t used=0;
    for (int i=0;i<3;i++){
        iface[i].bInterfaceNumber=i;
        cfg[i]=(struct usb_cfg_data){2,ep[i],iface+i};
        devs[i]=(struct device){cfg+i,infos+i};
        infos[i].configured=true;
        infos[i].common=(struct usb_dev_data){devs+i,usb_hid_devlist};
        usb_hid_devlist=&infos[i].common;
        for(int j=0;j<2;j++){
            ep[i][j].ep_addr=j?0:128;
            struct usb_ep_descriptor endpoint={ep[i][j].ep_addr,3,64};
            assert(!usb_validate_ep_cfg_data(&endpoint,cfg+i,&used));
            assert(ep[i][j].ep_addr==(j?0:128)+1+i);
            assert(endpoint.bEndpointAddress==ep[i][j].ep_addr);
        }
        printf("模擬割当 HID_%d IN %02x OUT %02x　各64バイト\n",i,ep[i][0].ep_addr,ep[i][1].ep_addr);
    }
    const struct hid_ops manage={.int_out_ready=got}, typing={.int_in_ready=key};
    infos[0].ops=&manage; infos[NORMAL].ops=&typing;
    assert(!nt_usb_init()); nt_usb_connected(true);
    uint8_t bytes[64]={2,1}, *data=bytes;
    int32_t length=2;
    struct usb_setup_packet q={0,2,0x302,USB_HID_SET_REPORT};
    for(q.wIndex=0;q.wIndex<3;q.wIndex++) if(q.wIndex!=CONTACT)
        assert(hid_class_handle_req(&q,&length,&data)==-ENOTSUP && !nt_usb_enabled());
#ifdef NT_COMPAT
    // 6種類の記憶域状態、復旧ボタン、配置、初期化成否の組合せ。
    for (int storage=0;storage<6;++storage) for (int flags=0;flags<8;++flags) {
        __usb_descriptor_start[0]=(struct usb_desc_header){0x05ac,0x0265,3};
        bool ok=nt_use_control(storage==2,flags&1,!(flags&2),(flags&4)?-EIO:0);
        assert(ok==(storage==2 && flags==0) && ok==nt_compat_running);
        assert(__usb_descriptor_start[0].idVendor==(ok?0x05ac:0x3434));
        assert(__usb_descriptor_start[0].idProduct==(ok?0x0265:0x0440));
        assert(!__usb_descriptor_start[0].iSerialNumber);
    }
    puts("合格　起動時48条件。準備完了かつ正常時のみ互換動作、それ以外は保守接続");
    __usb_descriptor_start[0]=(struct usb_desc_header){0x05ac,0x0265,3};
    assert(nt_use_control(true,false,true,0) && !__usb_descriptor_start[0].iSerialNumber);
    assert(nt_management_descriptor[4]==0x0b);
    infos[0].ops=&nt_control_ops;
#ifdef NT_LAUNCHER
    nt_settings_init();
    uint8_t tmp[64]={0}, *packet=tmp;
    int32_t total=64;
    struct usb_setup_packet spec={0,64,0x03e5,USB_HID_GET_REPORT};
    assert(!hid_class_handle_req(&spec,&total,&packet) && total==64 && packet[0]==0xe5 && !memcmp(packet+1,"NGL1",4));
    memcpy(tmp,packet,64);
    packet=tmp;
    spec.bRequest=USB_HID_SET_REPORT;
    assert(hid_class_handle_req(&spec,&total,&packet));
    tmp[5]=0x51;
    write32(tmp+60,checksum(tmp+1));
    assert(hid_class_handle_req(&spec,&total,&packet));
    spec.bRequest=USB_HID_GET_REPORT;
    for(int n=0;n<64;n++) {
        spec.wLength=n;
        assert(hid_class_handle_req(&spec,&total,&packet));
    }
    spec.wLength=64;
    for(int i=0;i<2;i++) assert(!hid_class_handle_req(&spec,&total,&packet));
    packet=tmp;
    total=64;
    spec.bRequest=USB_HID_SET_REPORT;
    assert(!hid_class_handle_req(&spec,&total,&packet));
    assert(!wakes && !nt_settings_pending() && !disables && !paused);
    puts("合格　設定E5の長さ、設定照合、同値時の保存抑止、保守・診断との分離");
#endif
    uint8_t blocked[17]={0xf3,1,'N','T','D','1',1};
    assert(exchange_id(0xf3,blocked,17,false));
    q.wIndex=0;
    assert(hid_class_handle_req(&q,&length,&data)==-ENOTSUP && !nt_usb_enabled());
    struct usb_setup_packet health={0,3,0x03f1,USB_HID_GET_REPORT};
    atomic_set(&nt_last_reason,NT_NOT_READY);
    assert(!hid_class_handle_req(&health,&length,&data) && length==3 && data[0]==0xf1 && !data[1] && data[2]==NT_NOT_READY);
    data=bytes;
    length=2;
#endif
    q.wIndex=CONTACT;
    assert(!hid_class_handle_req(&q,&length,&data) && nt_usb_enabled());
    q.bRequest=USB_HID_GET_REPORT;
    assert(!hid_class_handle_req(&q,&length,&data) && length==2 && data[0]==2 && data[1]==1);
    uint32_t written;
#ifndef NT_COMPAT
    assert(!hid_int_ep_write(devs,bytes,64,&written));
#endif
    assert(!hid_int_ep_write(devs+NORMAL,bytes,9,&written));
    for(int epn=1;epn<=3;++epn) hid_int_out(epn,USB_DC_EP_DATA_OUT);
#ifdef NT_COMPAT
    assert(out==0);
#else
    assert(out==1);
#endif
    struct nt_touch gesture={0};
    assert(!nt_edges(&gesture,8,8,nt_usb_enabled()));
    assert(nt_motion(&gesture,4,1) && nt_motion(&gesture,6,1));
    nt_tick(&gesture,ms,nt_usb_send);
    hid_int_in(0x81+NORMAL,USB_DC_EP_DATA_IN);
    ms+=4; nt_tick(&gesture,ms,nt_usb_send);
    assert(count[CONTACT]==1 && keyboard==1);
    hid_int_in(0x81+CONTACT,USB_DC_EP_DATA_IN);
    nt_tick(&gesture,ms,nt_usb_send);
    assert(!nt_edges(&gesture,0,8,true));
    for(int i=0;i<3;i++){ hid_int_in(0x81+CONTACT,USB_DC_EP_DATA_IN); ms+=4; nt_tick(&gesture,ms,nt_usb_send); }
    assert(count[NORMAL]==1 && count[CONTACT]==5 && !gesture.closing);
#ifdef NT_COMPAT
#if NT_FINGERS == 4
    hid_int_in(0x81+CONTACT,USB_DC_EP_DATA_IN); // 解放フレームの送信完了
    demo_tests();
#else
    assert(exchange_id(0xf3,blocked,17,false));
#endif
    transition_tests(&manage);
    assert(!count[0] && !nt_use_control(true,true,true,0));
    assert(__usb_descriptor_start[0].idVendor==0x3434 && __usb_descriptor_start[0].idProduct==0x0440);
    puts("互換試験　HID_0は状態照会と保守切替、シリアル無効、HID_1接点、HID_2通常入力。復旧時は元の識別値。");
#else
    assert(count[0]==1);
#endif
    printf("合格　Zephyrの割当・制御・完了通知を通し、管理・キーボードID2・%d接点ID2を分離。物理USB未接続の試験。\n",NT_FINGERS);
}
