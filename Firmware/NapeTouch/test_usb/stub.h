#ifndef NT_STUB_H
#define NT_STUB_H
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#define CONFIG_HID_INTERRUPT_EP_MPS 64
typedef atomic_int atomic_t;
#define atomic_get(a) atomic_load(a)
#define atomic_set(a,b) atomic_store(a,b)
#define atomic_clear(a) atomic_store(a,0)
struct device { int number; };
struct usb_setup_packet { uint16_t wValue, wLength;
#ifdef NT_STORAGE_HOST_TEST
    uint16_t wIndex;
#endif
};
typedef int (*control)(const struct device *,struct usb_setup_packet *,int32_t *,uint8_t **);
struct hid_ops {
    control get_report, set_report;
    void (*int_in_ready)(const struct device *);
};
const struct device *device_get_binding(const char *);
void usb_hid_register_device(const struct device *,const uint8_t *,size_t,const struct hid_ops *);
int usb_hid_init(const struct device *);
int hid_int_ep_write(const struct device *,const uint8_t *,uint32_t,uint32_t *);
uint32_t k_uptime_get_32(void);
#endif
