#ifndef NT_COMPAT_CONTROL_H
#define NT_COMPAT_CONTROL_H
#ifdef NT_COMPAT
#include <string.h>
#include <errno.h>
#ifdef NT_LAUNCHER
#include "nt_settings.h"
extern void nt_save_input(bool allowed);
#endif
#ifndef NT_USB_HOST_TEST
#include "runtime.h"
#include <zephyr/sys/byteorder.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_hid.h>
#endif

// F1は状態照会。F2は通常動作から保守への一回限りの切替で、設定や更新データを扱わない。
static uint8_t nt_management_descriptor[] = {
    0x06,0,0xff, 0x09,0x0b, 0xa1,1, 0x15,0, 0x26,255,0, 0x75,8,
    0x85,0xf1, 0x09,0xf1, 0x95,2, 0xb1,2,
    0x85,0xf2, 0x09,0xf2, 0x95,16, 0xb1,2,
#if NT_FINGERS == 4
    0x85,0xf3, 0x09,0xf3, 0x95,16, 0xb1,2,
    0x85,0xf4, 0x09,0xf4, 0x95,16, 0xb1,2,
#ifdef NT_LAUNCHER
    0x85,0xe5, 0x09,0xe5, 0x95,63, 0xb1,2,
#endif
#endif
    0xc0
};
extern atomic_t nt_last_reason;
extern struct usb_desc_header __usb_descriptor_start[];
bool nt_compat_running;

enum { NT_GATE_IDLE, NT_OFFER, NT_READ, NT_REQUESTED, NT_CONSUMED };
static atomic_t nt_exchange;
static uint32_t nt_started;
static uint8_t nt_offer[17];
static uint32_t nt_sequence;
#if NT_FINGERS == 4
enum { NT_DEMO_CANCEL = NT_CONSUMED + 1, NT_DEMO_COMMIT, NT_DEMO_RETURN, NT_DEMO_PAIR };
extern void nt_report_totals(uint8_t out[16]);
static uint32_t nt_demo_time;

// 確認後すぐに入力処理側で一度だけ引き取る。利用中・切断・遅延では繰越さず破棄する。
int nt_take_demo(bool ready) {
    int action = atomic_get(&nt_exchange);
    if (action != NT_DEMO_CANCEL && action != NT_DEMO_COMMIT && action != NT_DEMO_RETURN && action != NT_DEMO_PAIR)
        return 0;
    uint32_t age = k_uptime_get_32() - nt_demo_time;
    if (!atomic_cas(&nt_exchange, action, NT_GATE_IDLE) || !ready || age >= 100u ||
        !nt_compat_running || !nt_usb_enabled())
        return 0;
    return action - NT_DEMO_CANCEL + 1;
}
#endif

static bool nt_accepts_report(uint16_t value) {
#if NT_FINGERS == 4
    if (value == 0x03f3)
        return true;
#endif
    return value == 0x03f2;
}

// 誤操作と前回応答の使い回しを防ぐ照合値。利用者の本人認証は行わない。
static void nt_cancel_exchange(void) {
#ifdef NT_LAUNCHER
    nt_settings_cancel();
#endif
    if (atomic_get(&nt_exchange) != NT_CONSUMED)
        atomic_set(&nt_exchange, NT_GATE_IDLE);
}

static int nt_inspect(const struct device *dev, struct usb_setup_packet *req,
                      int32_t *len, uint8_t **data) {
    static _Alignas(4) uint8_t result[17];
    (void)dev;
    if (!nt_compat_running || req->wIndex || !req->wLength)
        return -ENOTSUP;
#ifdef NT_LAUNCHER
    if (req->wValue==0x03e5) {
        static _Alignas(4) uint8_t reply[64];
        if (req->wLength!=sizeof reply || atomic_get(&nt_exchange)!=NT_GATE_IDLE)
            return -ENOTSUP;
        *len=sizeof reply;
        *data=reply;
        return nt_settings_get(reply);
    }
#endif
    if (nt_accepts_report(req->wValue)) {
        if ((uint8_t)req->wValue != nt_offer[0] || req->wLength != sizeof nt_offer || atomic_get(&nt_exchange) != NT_OFFER ||
            k_uptime_get_32() - nt_started >= 3000u) {
            nt_cancel_exchange();
            return -ENOTSUP;
        }
        memcpy(result, nt_offer, sizeof nt_offer);
        atomic_set(&nt_exchange, NT_READ);
        *len = sizeof nt_offer;
#if NT_FINGERS == 4
    } else if (req->wValue == 0x03f4 && req->wLength==sizeof result) {
        result[0]=0xf4;
        nt_report_totals(result+1);
        *len=sizeof result;
#endif
    } else if (req->wValue == 0x03f1) {
        result[0] = 0xf1;
        result[1] = nt_usb_enabled();
        result[2] = (uint8_t)atomic_get(&nt_last_reason);
        *len = req->wLength < 3 ? req->wLength : 3;
    } else {
        return -ENOTSUP;
    }
    *data = result;
    return 0;
}

static int nt_confirm(const struct device *dev, struct usb_setup_packet *req,
                      int32_t *len, uint8_t **data) {
    (void)dev;
#ifdef NT_LAUNCHER
    if (req->wValue==0x03e5) {
        if (!nt_compat_running || req->wIndex || req->wLength!=64 ||
            *len!=64 || atomic_get(&nt_exchange)!=NT_GATE_IDLE)
            return -ENOTSUP;
        int rc=nt_settings_put(*data);
        if (!rc && nt_settings_pending()) nape_maintenance_wake();
        return rc;
    }
    if (nt_settings_pending()) return -EBUSY;
#endif
    if (!nt_compat_running || req->wIndex || !nt_accepts_report(req->wValue))
        return -ENOTSUP;
    const uint8_t *p = *data;
    uint32_t now = k_uptime_get_32();
    int state = atomic_get(&nt_exchange);
    if (state == NT_CONSUMED)
        return -ENOTSUP;
    if (state != NT_GATE_IDLE && now - nt_started >= 3000u)
        nt_cancel_exchange();
    if (!p || *len != 17 || req->wLength != 17 || p[0] != (uint8_t)req->wValue)
        goto invalid;
#if NT_FINGERS == 4
    if (p[0] == 0xf3) {
        if (!nt_usb_enabled() || (memcmp(p + 2, "NTD1", 4) && memcmp(p + 2, "NTD2", 4) &&
                                  memcmp(p + 2, "NTD3", 4)
#ifdef NT_LAUNCHER
                                  && memcmp(p + 2, "NTD4", 4)
#endif
                                  ))
            goto invalid;
    } else
#endif
    if (memcmp(p + 2, "NTM1", 4))
        goto invalid;
    if (p[1] == 1 && atomic_get(&nt_exchange) == NT_GATE_IDLE &&
        !p[14] && !p[15] && !p[16] && memcmp(p + 6, (uint8_t[8]){0}, 8)) {
        nt_started = now;
        memcpy(nt_offer, p, 14);
        nt_offer[1] = 0x81;
        if (!nt_sequence)
            nt_sequence = k_cycle_get_32();
        uint32_t tag = ++nt_sequence;
        nt_offer[14] = (uint8_t)tag;
        nt_offer[15] = (uint8_t)(tag >> 8);
        nt_offer[16] = (uint8_t)(tag >> 16);
        atomic_set(&nt_exchange, NT_OFFER);
        return 0;
    }
    if (p[1] == 2 && atomic_get(&nt_exchange) == NT_READ &&
        p[0] == nt_offer[0] && !memcmp(p + 2, nt_offer + 2, 15)) {
#if NT_FINGERS == 4
        if (p[0] == 0xf3) {
            nt_demo_time = now;
            atomic_set(&nt_exchange, NT_DEMO_CANCEL + (p[5] - '1'));
            return 0;
        }
#endif
        atomic_set(&nt_exchange, NT_REQUESTED);
        nape_maintenance_wake();
        return 0;
    }
invalid:
    nt_cancel_exchange();
    return -ENOTSUP;
}
static struct hid_ops nt_control_ops = { .get_report=nt_inspect, .set_report=nt_confirm };

static bool nt_use_control(bool owned, bool recovery, bool layout_ok, int touch_rc) {
    nt_compat_running = owned && !recovery && layout_ok && touch_rc == 0;
    struct usb_device_descriptor *d = (void *)__usb_descriptor_start;
    d->iSerialNumber = 0;
    if (!nt_compat_running) {
        d->idVendor = sys_cpu_to_le16(0x3434);
        d->idProduct = sys_cpu_to_le16(0x0440);
    }
    return nt_compat_running;
}

// USB割込みの外で、制御転送を完了してから切り替える。永続領域は使わない。
// HID登録はリストへの追加なので二度行わない。切断中に同じ領域の内容だけを交換する。
static int nt_switch_usb(bool idle, const uint8_t maintenance[25],
                         const struct hid_ops *ops, int (*enable)(void)) {
    if (!nt_compat_running || atomic_get(&nt_exchange) != NT_REQUESTED)
        return 0;
    if (!idle || k_uptime_get_32() - nt_started >= 3000u) {
        nt_cancel_exchange();
        return -EBUSY;
    }
    k_msleep(200);
    if (!atomic_cas(&nt_exchange, NT_REQUESTED, NT_CONSUMED))
        return -ECANCELED;
    nape_runtime_pause();
    int rc = usb_disable();
    if (rc) {
        nape_runtime_start();
        return rc;
    }
    struct usb_device_descriptor *d = (void *)__usb_descriptor_start;
    const struct usb_device_descriptor original = *d;
    struct hid_ops prior_ops = nt_control_ops;
    uint8_t original_report[sizeof nt_management_descriptor];
    memcpy(original_report, nt_management_descriptor, sizeof original_report);
    nt_use_control(false, true, true, 0);
    nt_control_ops = *ops;
    // 同一長を維持するため、冒頭に既存の用途ページと論理最大値を再宣言する。
    const uint8_t globals[] = {
        0x06,0x5d,0xff,0x26,255,0,
#if NT_FINGERS == 4
        0x15,0,0x75,8,0x95,64,0x35,0,
        0x15,0,0x75,8,0x95,64,0x35,0,
#ifdef NT_LAUNCHER
        0x15,0,0x75,8,0x95,64,0x35,0,
#endif
#endif
    };
    _Static_assert(sizeof globals + 25 == sizeof nt_management_descriptor, "保守記述子の長さ不一致");
    memcpy(nt_management_descriptor, globals, sizeof globals);
    memcpy(nt_management_descriptor + sizeof globals, maintenance, 25);
    k_msleep(250);
    rc = enable();
    if (rc) {
        if (usb_dc_detach())
            return rc;
        *d = original;
        nt_control_ops = prior_ops;
        memcpy(nt_management_descriptor, original_report, sizeof original_report);
        nt_compat_running = true;
        k_msleep(250);
        int restore_rc = enable();
        nape_runtime_start();
        return restore_rc ? restore_rc : rc;
    }
    nape_runtime_recovery();
    indicator_recovery();
    return 1;
}
#endif
#endif
