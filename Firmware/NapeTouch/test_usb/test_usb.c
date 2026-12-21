#include "stub.h"
#include "../nt_usb.h"
#include "../nt_packet.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#ifdef NT_COMPAT
static const struct device touch = {1}, old = {2};
#else
static const struct device touch = {2}, old = {1};
#endif
static const struct hid_ops *ops;
static const uint8_t *dma;
static uint32_t now, accepted;
static bool missing, interrupt_loss;
static int error;

uint32_t k_uptime_get_32(void) { return now; }
const struct device *device_get_binding(const char *name)
{
    assert(!strcmp(name,touch.number==1 ? "HID_1" : "HID_2"));
    return missing ? NULL : &touch;
}
void usb_hid_register_device(const struct device *dev,const uint8_t *d,size_t len,
                             const struct hid_ops *callbacks)
{
    assert(dev == &touch && len > 6 && d[len-1] == 0xc0);
    if (touch.number==1)
        assert(!memcmp(d,(uint8_t[]){5,1,9,2,0xa1,1},6));
    else
        assert(!memcmp(d,(uint8_t[]){5,13,9,5,0xa1,1},6));
    /* 最上位用途ごとに入力領域を分け、短い空報が宣言下限を割らないことを確認する。 */
    unsigned id = 0, width = 0, count = 0, features[256] = {0}, bits[256]={0}, depth = 0, tops=0;
    for (size_t i=0; i<len;) {
        uint8_t command=d[i++];
        unsigned n=command & 3;
        assert(n <= 2 && i+n <= len);
        unsigned v=n ? d[i] : 0;
        if (n==2) v += 256u*d[i+1];
        switch (command & 0xfc) {
        case 0x84: assert(v<256); id=v; break;
        case 0x74: width=v; break;
        case 0x94: count=v; break;
        case 0xa0: if (!depth++) ++tops; break;
        case 0xc0: assert(depth>0); depth--; break;
        case 0x80:
            assert((id==2 || id==0x3f || id==0x44) && depth>0);
            bits[id]+=width*count;
            break;
        case 0xb0: assert(width==8); features[id]=count; break;
        }
        i+=n;
    }
    assert(!depth);
    if (touch.number==1) {
        assert(tops==3 && bits[2]==7*8 && bits[0x3f]==16*8 && bits[0x44]==(NT_FRAME_LEN-1)*8);
    } else assert(tops==1 && bits[2]==(NT_FRAME_LEN-1)*8);
    assert(features[1]==4 && features[2]==1 && features[0x99]==2);
    assert(features[0xdb]==(touch.number==1 ? 75u : 20u));
    assert(features[0xd9]==(touch.number==1 ? 16u : 0u));
    ops=callbacks;
}
int usb_hid_init(const struct device *dev) { assert(dev==&touch); return error; }
int hid_int_ep_write(const struct device *dev,const uint8_t *p,uint32_t len,uint32_t *sent)
{
    assert(dev==&touch && (len==12 || len==NT_FRAME_LEN));
    if (error) return error;
    dma=p;
    *sent = interrupt_loss ? len-1 : len;
    accepted++;
    return 0;
}
static int set(uint16_t id, uint8_t *data,int32_t n)
{
    struct usb_setup_packet s={id,(uint16_t)n};
    return ops->set_report(&touch,&s,&n,&data);
}
static uint8_t *get(uint16_t id,uint16_t size,int expected)
{
    struct usb_setup_packet s={id,size};
    uint8_t *p=NULL;
    int32_t len=0;
    int rc=ops->get_report(&touch,&s,&len,&p);
    if (expected<0) assert(rc==expected);
    else assert(rc==0 && p && len==expected && p[0]==(uint8_t)id);
    return p;
}
static void enable(void)
{
    assert(!set(0x302,(uint8_t[]){2,1},2) && nt_usb_enabled());
}
static int signed_le16(const uint8_t *p)
{
    int value=p[0]+256*p[1];
    return value>=32768 ? value-65536 : value;
}
static uint32_t read_le32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static void verify_surface(const uint8_t *d9)
{
    assert(d9[0]==0xd9);
    const uint8_t *p=d9+1;
    uint32_t width=read_le32(p),height=read_le32(p+4);
    int left=signed_le16(p+8),bottom=signed_le16(p+10);
    int right=signed_le16(p+12),top=signed_le16(p+14);
    assert(width==15000 && height==10000 && left==-right && bottom==-top);
    assert(100u*(right-left)==100u*width && 100u*(top-bottom)==100u*height);
    /* 実際の送出バイトを使い、両端と中央で全指が面内かつ連続に移動することを確認。 */
    int last_x[NT_FINGERS]={0},last_y[NT_FINGERS]={0};
    for (int i=-1;i<=1;i++) {
        uint8_t frame[NT_PACKET_CAP];
        size_t len=nt_encode(frame,(uint32_t)(i+1)*4,0,NT_MOVE,
                             i*NT_CENTER_X_LIMIT,i*NT_CENTER_Y_LIMIT);
        assert(len==NT_FRAME_LEN);
        for (int f=0;f<NT_FINGERS;f++) {
            uint32_t packed=read_le32(frame+12+9*f);
            int x=(int)((packed+4096)&8191)-4096;
            int y=(int)(((packed>>13)+4096)&8191)-4096;
            assert(left<2*x && 2*x<right && bottom<2*y && 2*y<top);
            if (i!=-1) {
                assert(x-last_x[f]==NT_CENTER_X_LIMIT);
                assert(last_y[f]-y==NT_CENTER_Y_LIMIT);
            }
            last_x[f]=x;
            last_y[f]=y;
        }
    }
}
#ifdef NT_COMPAT
static void verify_grid(void)
{
    uint8_t d3[15],d0[16],a1[7];
    memcpy(d3,get(0x3d3,15,15),sizeof d3);
    memcpy(d0,get(0x3d0,16,16),sizeof d0);
    memcpy(a1,get(0x3a1,7,7),sizeof a1);
    const uint8_t *d9=get(0x3d9,17,17);
    int rows=d3[7], cols=d3[8], total=d3[2];
    assert(rows==20 && cols==30 && total==22 && d3[3]==cols && d0[1]==2);
    int maximum=signed_le16(d3+9);
    assert(maximum==12+9*NT_FINGERS && maximum<=CONFIG_HID_INTERRUPT_EP_MPS);
    printf("D3最大パケット長 %dバイト\n", maximum);
    /* 各セルに実際の領域番号を記録し、主面の欠け・重複・予備の混入を検出。 */
    uint8_t cells[22][30]={0};
    for (int i=0;i<2;i++) {
        const uint8_t *r=d0+2+7*i;
        assert(r[0]==i+1 && r[2]>0 && r[5]>0);
        assert(r[1]+r[2]<=total && r[4]+r[5]<=cols);
        for (int y=r[1];y<r[1]+r[2];y++)
            for (int x=r[4];x<r[4]+r[5];x++) {
                assert(!cells[y][x]);
                cells[y][x]=r[0];
            }
    }
    for (int y=0;y<total;y++)
        for (int x=0;x<cols;x++) {
            bool center=x==cols/2-1 || x==cols/2;
            assert(cells[y][x]==(y<rows ? 1 : (center ? 2 : 0)));
        }
    int mm=signed_le16(a1+3), step=signed_le16(a1+5);
    assert(mm>0 && step>0);
    assert(mm*cols*100==(int)read_le32(d9+1) && mm*rows*100==(int)read_le32(d9+5));
    assert(step*cols==signed_le16(d9+13)-signed_le16(d9+9));
    assert(step*rows==signed_le16(d9+15)-signed_le16(d9+11));
}
static void verify_properties(void)
{
    /* 実際の2バイト選択要求を模擬し、番号を含めた76バイトを確認する。 */
    assert(!set(0x301,(uint8_t[]){1,0xdb},2));
    assert(!memcmp(get(0x301,5,5),(uint8_t[]){1,0xdb,0,75,0},5));
    uint8_t db[76];
    const uint8_t *reply=get(0x3db,76,76);
    memcpy(db,reply,64);
    memcpy(db+64,reply+64,12);
    assert(db[1]==1);
    for (int request=1;request<=128;++request) {
        int size=request<76 ? request : 76;
        assert(!memcmp(get(0x3db,(uint16_t)request,size),db,(size_t)size));
    }
    const uint8_t ids[]={0xd1,0xd3,0xd0,0xa1,0xd9,0x7f};
    const uint8_t lengths[]={1,14,15,6,16,4};
    size_t pos=2;
    for (size_t i=0;i<sizeof ids;i++) {
        int n=1+lengths[i];
        assert(pos+2+n<=sizeof db && signed_le16(db+pos)==n);
        pos+=2;
        assert(db[pos]==ids[i]);
        assert(!set(0x301,(uint8_t[]){1,ids[i]},2));
        assert(!memcmp(get(0x301,5,5),(uint8_t[]){1,ids[i],0,lengths[i],0},5));
        assert(!memcmp(get(0x300+ids[i],128,n),db+pos,(size_t)n));
        if (ids[i]==0xd1) assert(db[pos+1]==0x81);
        if (ids[i]==0xd9) verify_surface(db+pos);
        pos+=(size_t)n;
    }
    assert(pos==sizeof db);
    verify_grid();
    assert(!set(0x301,(uint8_t[]){1,1,0xd9,0,0},5));
    assert(get(0x301,5,5)[3]==16);
    verify_surface(get(0x3d9,17,17));
    puts("模擬制御合格　複合報告76バイト、6副報告、主面30列20行、予備2列2行、重複なし、150×100mm");
}
#endif
int main(void)
{
    missing=true;
    assert(nt_usb_init()==-ENODEV);
    missing=false;
    error=-EIO;
    assert(nt_usb_init()==-EIO);
    nt_usb_connected(true);
    assert(!nt_usb_enabled());
    error=0;
    assert(!nt_usb_init());
    assert(set(0x302,(uint8_t[]){2,1},2)==-ENOTSUP);
    nt_usb_connected(true);
    assert(!nt_usb_enabled());
    assert(get(0x300,2,2)[1]==1);
    assert(get(0x302,2,2)[1]==0);
    get(0x302,1,1);
    get(0x302,0,-ENOTSUP);
    get(0x102,2,-ENOTSUP);
    get(0x388,1,-ENOTSUP);
    assert(set(0x302,(uint8_t[]){2,2},2)==-ENOTSUP);
    assert(set(0x302,(uint8_t[]){1,1},2)==-ENOTSUP);
    assert(set(0x302,(uint8_t[]){2},1)==-ENOTSUP);
    assert(set(0x301,(uint8_t[]){1,1,0xdb},3)==0);
#ifdef NT_COMPAT
    assert(get(0x301,5,5)[3]==75);
    verify_properties();
#else
    assert(get(0x301,5,5)[3]==20 && get(0x3db,64,21)[4]==0xd9);
    verify_surface(get(0x3db,64,21)+4);
#endif
    assert(!memcmp(get(0x399,3,3),(uint8_t[]){0x99,0,0},3));
    assert(!set(0x399,(uint8_t[]){0x99,4,5},3));
    assert(!memcmp(get(0x399,3,3),(uint8_t[]){0x99,4,5},3));
#ifdef NT_COMPAT
    assert(!set(0x301,(uint8_t[]){1,0x99},2));
    assert(!memcmp(get(0x301,5,5),(uint8_t[]){1,0x99,0,2,0},5));
    assert(!memcmp(get(0x399,3,3),(uint8_t[]){0x99,4,5},3));
    assert(!set(0x301,(uint8_t[]){1,1,0x88},3));
    assert(get(0x301,5,5)[3]==0);
    assert(!set(0x399,(uint8_t[]){0x99,7},2));
    assert(get(0x399,3,3)[1]==7 && get(0x399,3,3)[2]==5);
    assert(!nt_usb_enabled());
#else
    get(0x3d9,17,-ENOTSUP);
    assert(set(0x301,(uint8_t[]){1,1,0xd9},3)==-ENOTSUP);
    assert(set(0x399,(uint8_t[]){0x99,7},2)==-ENOTSUP);
#endif
    uint8_t packet[NT_PACKET_CAP];
    size_t n=nt_encode(packet,12,0,NT_BEGIN,0,0);
    assert(n==NT_FRAME_LEN && n==(NT_FINGERS==3 ? 39u : 48u));
    assert(!nt_usb_send(packet,n) && !accepted);
    enable();
    assert(!nt_usb_send(NULL,n) && !nt_usb_send(packet,n+1));
    assert(!nt_usb_send(packet,NT_FINGERS==3 ? 48u : 39u));
    error=-EAGAIN;
    assert(!nt_usb_send(packet,n) && !accepted);
    now+=249;
    assert(!nt_usb_send(packet,n) && nt_usb_enabled());
    now+=1;
    assert(!nt_usb_enabled());
    enable();
    assert(!nt_usb_send(packet,n) && !accepted);
    error=0;
    assert(nt_usb_send(packet,n) && accepted==1 && dma!=packet && !memcmp(dma,packet,n));
    memset(packet,0,sizeof packet);
    assert(dma[0]==2 && dma[8]==0x31);
    n=nt_encode(packet,16,1,NT_MOVE,80,0);
    ops->int_in_ready(&old);
    assert(!nt_usb_send(packet,n) && accepted==1);
    ops->int_in_ready(&touch);
    assert(nt_usb_send(packet,n) && accepted==2);
    nt_usb_connected(false);
    assert(!nt_usb_enabled() && !nt_usb_send(packet,n));
    nt_usb_connected(true);
    assert(!nt_usb_enabled() && !get(0x399,3,3)[2]);
    enable();
    now=UINT32_MAX-50;
    assert(nt_usb_send(packet,n));
    now+=250;
    assert(!nt_usb_enabled() && !nt_usb_send(packet,n));
    ops->int_in_ready(&touch);
    enable();
    n=nt_encode(packet,20,2,NT_EMPTY,0,0);
    assert(nt_usb_send(packet,n));
    ops->int_in_ready(&touch);
    /* 旧形式の空報と、全接点を無効にした固定長の空報の両方を受け付ける。 */
    assert(packet[7]==0 && (n==12 || n==NT_FRAME_LEN));
    memset(packet+12,0,NT_FRAME_LEN-12);
    assert(nt_usb_send(packet,n==12 ? NT_FRAME_LEN : 12));
    ops->int_in_ready(&touch);
    assert(!set(0x302,(uint8_t[]){2,0},2) && !nt_usb_enabled());
    enable();
    interrupt_loss=true;
    assert(!nt_usb_send(packet,n) && !nt_usb_enabled());
    printf("模擬USB合格　%s　%d接点%dバイト　記述子・制御照会・明示有効化・転送中の保持・再接続・無応答・異常応答。実機列挙とOS解釈は未検証。\n",
           touch.number==1 ? "互換試験用 HID_1" : "通常用 HID_2", NT_FINGERS, NT_FRAME_LEN);
}
