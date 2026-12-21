#ifndef NAPE_TOUCH_PACKET_H
#define NAPE_TOUCH_PACKET_H

#include <stddef.h>
#include <stdint.h>

#define NT_PACKET_CAP 128
#ifndef NT_FINGERS
#define NT_FINGERS 3
#endif
#if NT_FINGERS != 3 && NT_FINGERS != 4
#error "接点数は3または4を指定してください"
#endif
#define NT_FRAME_LEN (12 + NT_FINGERS * 9)
#define NT_CENTER_X_LIMIT 2600
#define NT_CENTER_Y_LIMIT 2200

enum nt_phase { NT_BEGIN, NT_MOVE, NT_END, NT_EMPTY };

/* 右と下が正。接点中心を指定する。返り値は報告IDを含む送信長で、
 * 空は12、3接点は39、4接点は48、不正な引数は0。送信完了までは出力を保持する。 */
size_t nt_encode(uint8_t out[NT_PACKET_CAP], uint32_t elapsed_ms,
                 uint8_t counter, enum nt_phase phase, int16_t x, int16_t y);

/* スクロール専用の2接点。空は12バイト、それ以外は30バイト。 */
size_t nt_encode_pair(uint8_t out[NT_PACKET_CAP], uint32_t elapsed_ms,
                      enum nt_phase phase, int16_t x, int16_t y);

#endif
