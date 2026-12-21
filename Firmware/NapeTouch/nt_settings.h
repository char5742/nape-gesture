#ifndef NT_SETTINGS_H
#define NT_SETTINGS_H
#include <stdbool.h>
#include <stdint.h>

/* 順序は01、02、03、04、M1、M2、小丸、ダイヤル左、ダイヤル右。 */
struct nt_action {
    uint8_t kind, code, mods, reserved;
};

struct nt_settings {
    uint8_t version, flags;
    uint16_t angle;
    struct nt_action actions[9];
};

void nt_settings_init(void);
/* 呼出側でレポートIDを含む64バイトの要求に限定する。 */
int nt_settings_get(uint8_t out[64]);
int nt_settings_put(const uint8_t in[64]);
bool nt_settings_pending(void);
void nt_settings_process(bool idle);
void nt_settings_copy(struct nt_settings *out);
void nt_settings_cancel(void);
#endif
