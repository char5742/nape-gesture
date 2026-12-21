#include "nt_packet.h"

enum { prefix_size = 12, touch_size = 9, half_span = 960,
       separation = 2 * half_span / (NT_FINGERS - 1) };

_Static_assert(prefix_size + NT_FINGERS * touch_size == NT_FRAME_LEN,
               "接点数と報告長が一致しません");
_Static_assert(NT_FRAME_LEN <= NT_PACKET_CAP,
               "送信バッファが不足しています");
_Static_assert(NT_CENTER_X_LIMIT + half_span < 4096 && NT_CENTER_Y_LIMIT < 4096,
               "接点が符号付き13ビットの範囲を超えています");

static int bounded(int position, int limit)
{
    return position > limit ? limit : position < -limit ? -limit : position;
}

static void encode_contact(uint8_t *dest, int x, int y, unsigned id, enum nt_phase phase)
{
    /* 先頭32ビットは下位から X 13、上向き正の Y 13、指種 3、状態 3。
     * 接点番号とは別に、左から人差し指・中指・薬指・小指を表す。 */
    const int lifting = phase == NT_END;
    const uint32_t finger = 1u + id;
    const uint32_t transition = 1u << 29, near_surface = 1u << 30, contact = 1u << 31;
    uint32_t point = ((uint32_t)x & 8191u) | (((uint32_t)-y & 8191u) << 13);
    point |= finger << 26;
    if (phase != NT_BEGIN)
        point |= contact;
    if (phase != NT_MOVE)
        point |= near_surface | transition;
    for (unsigned i = 0; i < 4; ++i)
        dest[i] = (uint8_t)(point >> (8u * i));

    /* 接触圧は弱すぎて浮いた指と解釈されないよう8ビット幅の約1/8を仮採用。
     * クリック信号は出さず、解放で接触面を縮める。 */
    dest[4] = lifting ? 48 : 120;
    dest[5] = lifting ? 36 : 90;
    dest[6] = lifting ? 4 : 24;
    dest[7] = lifting ? 0 : 32;
    dest[8] = (uint8_t)((4u << 5) | id);
}

static void encode_prefix(uint8_t *out, uint32_t elapsed_ms, enum nt_phase phase)
{
    /* 3バイトのうち上位21ビットが経過ミリ秒。8.192秒ごとに
     * 時刻が逆行しないように上位バイトも更新する。 */
    uint32_t ticks = (elapsed_ms << 3) | 4u;
    out[0] = 0x02;
    for (unsigned i = 1; i <= 6; ++i)
        out[i] = 0;
    out[7] = (uint8_t)(phase != NT_EMPTY);
    out[8] = 0x31;
    out[9] = (uint8_t)ticks;
    out[10] = (uint8_t)(ticks >> 8);
    out[11] = (uint8_t)(ticks >> 16);
}

size_t nt_encode_pair(uint8_t out[NT_PACKET_CAP], uint32_t elapsed_ms,
                      enum nt_phase phase, int16_t x, int16_t y)
{
    if (!out || (unsigned)phase > NT_EMPTY)
        return 0;
    encode_prefix(out, elapsed_ms, phase);
    if (phase == NT_EMPTY)
        return prefix_size;
    const int cx = bounded(x, NT_CENTER_X_LIMIT);
    const int cy = bounded(y, NT_CENTER_Y_LIMIT);
    encode_contact(out + prefix_size, cx - half_span / 2, cy, 1u, phase);
    encode_contact(out + prefix_size + touch_size, cx + half_span / 2, cy, 2u, phase);
    return prefix_size + 2 * touch_size;
}

size_t nt_encode(uint8_t out[NT_PACKET_CAP], uint32_t elapsed_ms,
                 uint8_t counter, enum nt_phase phase, int16_t x, int16_t y)
{
    if (!out || (unsigned)phase > NT_EMPTY)
        return 0;

    /* USBの接点報告には独立の連番欄がない。送信順は呼出側で管理する。 */
    (void)counter;
    encode_prefix(out, elapsed_ms, phase);
    if (phase == NT_EMPTY)
        return prefix_size;

    /* 中心だけを制限し、端でも指の間隔と接点IDを崩さない。 */
    int cx = bounded(x, NT_CENTER_X_LIMIT);
    int cy = bounded(y, NT_CENTER_Y_LIMIT);
    for (int i = 0; i < NT_FINGERS; ++i)
        encode_contact(out + prefix_size + i * touch_size,
                       cx - half_span + i * separation, cy, (unsigned)i + 1u, phase);
    return NT_FRAME_LEN;
}
