/* 接点の各フィールドを独立に読み戻すホスト試験。機器への接続は行わない。 */
#include "nt_packet.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int signed_coordinate(unsigned value)
{
    int x = (int)(value % 8192u);
    return x < 4096 ? x : x - 8192;
}

static void check_frame(int x, int y, uint32_t ms, enum nt_phase phase)
{
    uint8_t bytes[NT_PACKET_CAP];
    memset(bytes, 0xad, sizeof bytes);
    size_t n = nt_encode(bytes, ms, (uint8_t)ms, phase, (int16_t)x, (int16_t)y);
    assert(n == (phase == NT_EMPTY ? 12u : NT_FINGERS == 4 ? 48u : 39u));
    for (size_t i = n; i < sizeof bytes; ++i)
        assert(bytes[i] == 0xad);
    assert(bytes[0] == 2 && bytes[8] == 0x31);
    for (int i = 1; i < 7; ++i)
        assert(!bytes[i]);
    assert(bytes[7] == (phase != NT_EMPTY));
    uint32_t stamp = bytes[9] + 256u * bytes[10] + 65536u * bytes[11];
    assert(stamp % 8u == 4u && stamp / 8u == ms % 2097152u);
    if (phase == NT_EMPTY)
        return;

    const int offsets3[] = {-960, 0, 960};
    const int offsets4[] = {-960, -320, 320, 960};
    const int *offsets = NT_FINGERS == 3 ? offsets3 : offsets4;
    for (unsigned i = 0; i < NT_FINGERS; ++i) {
        const uint8_t *c = bytes + 12 + 9 * i;
        int px = signed_coordinate(c[0] + 256u * c[1]);
        int py = -signed_coordinate(c[1] / 32u + 8u * c[2] + 2048u * c[3]);
        assert(px - offsets[i] == (x < -2600 ? -2600 : x > 2600 ? 2600 : x));
        assert(py == (y < -2200 ? -2200 : y > 2200 ? 2200 : y));
        assert((c[3] / 4u) % 8u == i + 2u);
        assert(c[3] / 32u == (phase == NT_BEGIN ? 3u : phase == NT_MOVE ? 4u : 7u));
        assert(c[4] >= c[5] && c[5] && c[6]);
        assert(c[7] == (phase == NT_END ? 0 : 32));
        assert(c[8] % 16u == i + 1u && c[8] / 32u == 4);
    }
}

int main(void)
{
    uint8_t bytes[NT_PACKET_CAP];
    assert(!nt_encode(NULL, 0, 0, NT_EMPTY, 0, 0));
    assert(!nt_encode(bytes, 0, 0, (enum nt_phase)99, 0, 0));
    /* 入力の全域を正負逆の組で走査。時刻も複数回周回させる。 */
    for (int i = -32768; i <= 32767; ++i)
        for (int phase = NT_BEGIN; phase <= NT_EMPTY; ++phase)
            check_frame(i, -1 - i, (uint32_t)i * 300001u, (enum nt_phase)phase);
    const uint32_t times[] = {0u, 8191u, 8192u, 8193u, 2097151u, 2097152u, UINT32_MAX};
    for (size_t j = 0; j < sizeof times / sizeof times[0]; ++j)
        check_frame(0, 0, times[j], NT_MOVE);
    printf("合格　%d接点、座標全域の組65536通り×4状態、時刻境界7件、異常入力2件\n",
           NT_FINGERS);
    return 0;
}
