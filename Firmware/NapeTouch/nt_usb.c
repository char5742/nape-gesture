#include "nt_usb.h"
#include "nt_packet.h"
#include <errno.h>
#include <string.h>
#ifdef NT_USB_HOST_TEST
#include "test_usb/stub.h"
#else
#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_hid.h>
#endif

/* 管理用の HID_0 は共有しない。通常版では追加の HID_2 のみを使う。
 * 互換試験版ではマウスを別ポートに分離し、接点を HID_1 に置く。 */
enum {
    SELECT = 1, TOUCH = 2, OPTIONS = 0x99, PROPERTIES = 0xdb,
    HEADER = 12, FRAME = NT_FRAME_LEN, MAX_WAIT_MS = 250
};
_Static_assert(FRAME <= CONFIG_HID_INTERRUPT_EP_MPS && FRAME <= NT_PACKET_CAP,
               "接点報告を1回で送信できません");

/* D9の寸法は1/100mm単位の32ビット、境界は符号付き16ビット。
 * 仮想面を5mm格子に分割。境界は接点座標の2倍で表す仮定。 */
enum {
    WIDTH_MM = 150, HEIGHT_MM = 100, PITCH_MM = 5, UNITS_PER_MM = 50,
    COLS = WIDTH_MM/PITCH_MM, ROWS = HEIGHT_MM/PITCH_MM,
    EDGE_X = WIDTH_MM * UNITS_PER_MM,
    EDGE_Y = HEIGHT_MM * UNITS_PER_MM,
    /* 中央下側の予備領域には主面の外に1cm四方を確保。 */
    AUX_SIDE = 10/PITCH_MM, TOTAL_ROWS = ROWS + AUX_SIDE,
    GRID_STEP = 2*EDGE_X/COLS
};
_Static_assert(EDGE_X/2 < 4096 && EDGE_Y/2 < 4096, "接点の座標範囲を超えています");
_Static_assert(GRID_STEP*ROWS == 2*EDGE_Y && GRID_STEP*COLS == 2*EDGE_X,
               "仮想格子の間隔が面の境界と一致しません");
_Static_assert(AUX_SIDE > 0 && AUX_SIDE <= COLS && TOTAL_ROWS <= 255,
               "予備領域が行列の範囲を超えています");
#define LE16(v) ((uint16_t)(v) & 255u), ((uint16_t)(v) >> 8)
#define LE32(v) LE16(v), LE16((uint32_t)(v) >> 16)
static const uint8_t geometry[] = {
    PROPERTIES, 1,
#ifdef NT_COMPAT
    /* 副報告はID込みの長さ、ID、データの順。D3の先頭は格納順・行・列と版。
     * D3は総行列と有効行列を分離し、D0の主領域には有効面全体を使う。
     * A1の格子間隔はmmとD9の境界単位で表す仮定。実機の解釈は要検証。 */
    LE16(2), 0xd1, 0x81,
    /* D3の最大パケット長を入力報告の実際の最大長から算出。 */
    LE16(15), 0xd3, 1, TOTAL_ROWS, COLS, 1, 0, 0, ROWS, COLS, LE16(FRAME), 0, 0, 0, 0,
    LE16(16), 0xd0, 2,
        1, 0, ROWS, 1, 0, COLS, 0,
        2, ROWS, AUX_SIDE, 1, (COLS-AUX_SIDE)/2, AUX_SIDE, 0,
    LE16(7), 0xa1, LE16(0), LE16(PITCH_MM), LE16(GRID_STEP),
#endif
    LE16(17), 0xd9,
    LE32(WIDTH_MM * 100), LE32(HEIGHT_MM * 100),
    LE16(-EDGE_X), LE16(-EDGE_Y), LE16(EDGE_X), LE16(EDGE_Y),
#ifdef NT_COMPAT
    LE16(5), 0x7f, LE32(0)
#endif
};
#ifdef NT_COMPAT
_Static_assert(sizeof geometry == 76, "複合報告の長さが不正です");
/* 選択時のデータ長と直接照会時の実体を同じ表から取り出す。 */
static const uint8_t *subreport(uint8_t id, uint8_t *length)
{
    size_t pos = 2;
    while (pos + 2 < sizeof geometry) {
        size_t n = geometry[pos] + 256u * geometry[pos+1];
        pos += 2;
        if (!n || n > sizeof geometry - pos)
            break;
        if (geometry[pos] == id) {
            *length = (uint8_t)(n-1);
            return geometry + pos;
        }
        pos += n;
    }
    *length = 0;
    return NULL;
}
#endif

/* 報告2の宣言長にはビルド時に指定した全接点を含める。 */
#define FEATURE(id,n) 0x85,(id),0x09,(id),0x95,(n),0xb1,0x02
static const uint8_t description[] = {
#ifdef NT_COMPAT
    /* 主用途1:2。先頭のボタンと相対XYは接点フレームでは常にゼロ。
     * センサーの相対量を二重にマウスとして送ることはない。 */
    0x05,1, 0x09,2, 0xa1,1, 0x85,TOUCH,
    0x09,1, 0xa1,0,
    0x05,9, 0x19,1, 0x29,3, 0x15,0, 0x25,1,
    0x75,1, 0x95,3, 0x81,2, 0x95,5, 0x81,1,
    0x05,1, 0x09,0x30, 0x09,0x31, 0x15,0x81, 0x25,0x7f,
    0x75,8, 0x95,2, 0x81,6, 0x95,4, 0x81,1, 0xc0,
    0xc0,
    /* 通常報告の宣言は番号を含む8バイトまで。可変長の拡張部は標準ドライバに渡す。
     * 固定長の宣言では離指後の12バイトをMac側で観測できなかった。
     * タッチパッドを独立した最上位用途とし、最大入力の領域も確保する。 */
    0x05,0x0d, 0x09,5, 0xa1,1,
    0x06,0,0xff, 0x15,0, 0x26,0xff,0, 0x09,0x0c, 0x85,0x3f, 0x95,16, 0x81,0x22, 0xc0,
    0x06,0,0xff, 0x09,0x0c, 0xa1,1, 0x75,8,
    0x09,0x0c, 0x85,0x44, 0x95,FRAME-1, 0x81,0,
    FEATURE(0xd9,16),
#else
    0x05,0x0d, 0x09,0x05, 0xa1,0x01,
    0x06,0x00,0xff, 0x15,0, 0x26,0xff,0x00, 0x75,8,
    0x85,TOUCH, 0x09,0x0c, 0x95,FRAME-1, 0x81,0x22,
#endif
    FEATURE(SELECT,4), FEATURE(TOUCH,1), FEATURE(OPTIONS,2),
    FEATURE(PROPERTIES,sizeof geometry-1), 0xc0
};

#if defined(NT_COMPAT) && NT_FINGERS == 4
// 端点で受け付けた接点・空報・転送完了・離指の累計。操作内容や座標は保存しない。
static atomic_t totals[4];
static void record(unsigned slot) {
    // 各項目の書き手は送信スレッドまたは完了割込みのいずれか一つ。
    atomic_set(&totals[slot], (uint32_t)atomic_get(&totals[slot])+1u);
}
void nt_report_totals(uint8_t out[16]) {
    for(unsigned i=0;i<4;i++){
        uint32_t v=(uint32_t)atomic_get(&totals[i]);
        for(unsigned j=0;j<4;j++) out[4*i+j]=(uint8_t)(v>>(8*j));
    }
}
#endif
static const struct device *port;
static atomic_t connected, active, pending, failed;
static uint32_t submitted, first_error;
static _Alignas(4) uint8_t transfer[NT_PACKET_CAP];
static uint8_t selected;
static uint8_t options[2];

void nt_usb_connected(bool ready)
{
    atomic_clear(&connected);
    atomic_clear(&active);
    atomic_clear(&pending);
    atomic_clear(&failed);
    selected = OPTIONS;
    memset(options, 0, sizeof options);
    if (port && ready)
        atomic_set(&connected, 1);
}

bool nt_usb_enabled(void)
{
    if (!atomic_get(&connected) || !atomic_get(&active))
        return false;
    /* 完了が返らない場合も入力を奪い続けない。転送領域の再利用は
     * 完了通知かバスリセットまで保留する。 */
    uint32_t now = k_uptime_get_32();
    if ((atomic_get(&pending) && now - submitted >= MAX_WAIT_MS) ||
        (atomic_get(&failed) && now - first_error >= MAX_WAIT_MS))
        atomic_clear(&active);
    return atomic_get(&active) != 0;
}

static int feature_read(const struct device *dev, struct usb_setup_packet *s,
                        int32_t *len, uint8_t **data)
{
    static _Alignas(4) uint8_t reply[sizeof geometry];
    if (dev != port || (s->wValue >> 8) != 3 || !s->wLength)
        return -ENOTSUP;
    reply[0] = (uint8_t)s->wValue;
    switch (reply[0]) {
    case 0:
        reply[1] = 1;
        *len = 2;
        break;
    case SELECT:
        reply[1] = selected;
        reply[2] = 0;
        reply[3] = selected == PROPERTIES ? sizeof geometry - 1 : sizeof options;
#ifdef NT_COMPAT
        /* 未実装の副報告は長さゼロとし、個体固有の情報は生成しない。 */
        if (selected == TOUCH)
            reply[3] = 1;
        else if (selected != PROPERTIES && selected != OPTIONS)
            (void)subreport(selected, &reply[3]);
#endif
        reply[4] = 0;
        *len = 5;
        break;
    case TOUCH:
        reply[1] = nt_usb_enabled();
        *len = 2;
        break;
    case OPTIONS:
        memcpy(reply + 1, options, sizeof options);
        *len = 1 + sizeof options;
        break;
    case PROPERTIES:
        memcpy(reply, geometry, sizeof geometry);
        *len = sizeof geometry;
        break;
    default: {
#ifdef NT_COMPAT
        uint8_t size;
        const uint8_t *r = subreport(reply[0], &size);
        if (!r)
            return -ENOTSUP;
        *len = 1 + size;
        memcpy(reply, r, (size_t)*len);
        break;
#else
        return -ENOTSUP;
#endif
    }
    }
    *data = reply;
    if (*len > s->wLength)
        *len = s->wLength;
    return 0;
}

static int feature_write(const struct device *dev, struct usb_setup_packet *s,
                         int32_t *len, uint8_t **data)
{
    if (dev != port || !atomic_get(&connected) || (s->wValue >> 8) != 3 ||
        !data || !*data || *len < 2 || *len != s->wLength || (*data)[0] != (uint8_t)s->wValue)
        return -ENOTSUP;
    const uint8_t *p = *data;
    switch (p[0]) {
    case SELECT:
#ifdef NT_COMPAT
        /* Zephyrは番号付きの2バイト要求もそのまま渡す。 */
        if (*len == 2) {
            selected = p[1];
            return 0;
        }
#endif
        if ((*len != 3 && *len != 5) || p[1] != 1)
            return -ENOTSUP;
#ifndef NT_COMPAT
        if (p[2] != PROPERTIES && p[2] != OPTIONS)
            return -ENOTSUP;
#endif
        selected = p[2];
        return 0;
    case OPTIONS:
#ifdef NT_COMPAT
        if (*len == 2) {
            options[0] = p[1];
            return 0;
        }
#endif
        if (*len != 3)
            return -ENOTSUP;
        memcpy(options, p + 1, sizeof options);
        return 0;
    case TOUCH:
        if (*len != 2 || p[1] > 1)
            return -ENOTSUP;
        atomic_clear(&failed);
        atomic_set(&active, p[1]);
        return 0;
    default:
        return -ENOTSUP;
    }
}

static void completed(const struct device *dev)
{
    if (dev == port) {
#if defined(NT_COMPAT) && NT_FINGERS == 4
        if(atomic_get(&pending)) record(2);
#endif
        atomic_clear(&pending);
    }
}

int nt_usb_init(void)
{
    static const struct hid_ops handlers = {
        .get_report = feature_read, .set_report = feature_write, .int_in_ready = completed
    };
    nt_usb_connected(false);
#ifdef NT_COMPAT
    port = device_get_binding("HID_1");
#else
    port = device_get_binding("HID_2");
#endif
    if (!port)
        return -ENODEV;
    usb_hid_register_device(port, description, sizeof description, &handlers);
    int result = usb_hid_init(port);
    if (result)
        port = NULL;
    return result;
}

bool nt_usb_send(const uint8_t *p, size_t len)
{
    if (!p || (len != FRAME && len != HEADER
#ifdef NT_LAUNCHER
               && len != 30
#endif
              ) || p[0] != TOUCH ||
        !nt_usb_enabled() || atomic_get(&pending))
        return false;
    /* DMAが呼出元のスタックを参照しないようにする。完了時の割込みで解放。 */
    memcpy(transfer, p, len);
    submitted = k_uptime_get_32();
    atomic_set(&pending, 1);
    uint32_t written = 0;
    if (!nt_usb_enabled()) {
        atomic_clear(&pending);
        return false;
    }
    if (hid_int_ep_write(port, transfer, (uint32_t)len, &written)) {
        /* 一時的な失敗なら次の入力周期で再試行する。連続失敗の起点は動かさない。 */
        if (!atomic_get(&failed)) {
            first_error = submitted;
            atomic_set(&failed, 1);
        }
        atomic_clear(&pending);
        return false;
    }
    atomic_clear(&failed);
    if (written != len) {
        atomic_clear(&active);
        return false;
    }
#if defined(NT_COMPAT) && NT_FINGERS == 4
    record(len==FRAME ? 0 : 1);
    if(len==FRAME && p[15]>>5==7) record(3);
#endif
    return true;
}
