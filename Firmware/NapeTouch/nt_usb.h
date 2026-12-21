#ifndef NAPE_NT_USB_H
#define NAPE_NT_USB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int nt_usb_init(void);
void nt_usb_connected(bool ready);
bool nt_usb_enabled(void);
/* 単一の入力スレッドから呼ぶ。true は転送の受付を表し、OSでの解釈は保証しない。 */
bool nt_usb_send(const uint8_t *p, size_t len);

#endif
