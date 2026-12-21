#include "nt_store.h"
#include "runtime.h"
#include <string.h>

/* 既存の履歴2セクタだけを使用。設定スロット・所有者・ペアリングには触れない。
 * 旧形式は16バイト単位。新形式は8行まとめて使い、どの行も旧形式の
 * 有効な履歴や未使用行と誤認されないよう識別する。 */
enum { FIRST = USER_BASE + 5u * SECTOR, SIZE = 128, NONE = 0xff };
_Static_assert(FIRST == 0xfa000u && SECTOR == 4096u &&
               FIRST + 2 * SECTOR == 0xfc000u, "履歴領域の配置が異なります");
static const uint8_t tag[8] = {'N','T','H','I','S','T','0','2'};
static const uint8_t seal[8] = {0};

static bool erased(const uint8_t *p, unsigned n) {
    for (unsigned i = 0; i < n; ++i)
        if (p[i] != 0xff) return false;
    return true;
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i));
}
static bool partial(const uint8_t *p, const uint8_t expected[8]) {
    unsigned i = 0;
    while (i < 8 && p[i] == expected[i]) ++i;
    return i && i < 8 && erased(p + i, 8 - i);
}

struct cursor {
    uint32_t sequence, generation, profile_gen, latest, free[2];
    uint8_t profile, data[40], marker;
};

/* 24〜27は反対側の消去予約、28〜31は消去完了。いずれも全ビット0で確定。
 * 後から一方向に書き足すため、本文のCRC計算では初期値に戻す。 */
static unsigned marker_length(const uint8_t *p) {
    unsigned n = 0;
    while (n < 8 && !p[n]) ++n;
    return erased(p + n, 8 - n) ? n : 9;
}

/* 既存の履歴は現在のプロファイル世代に一致する最新の番号を優先する。 */
static bool legacy(struct cursor *c, const uint8_t *p, uint32_t a, uint32_t want) {
    for (unsigned i = 0; i < SIZE; i += 16, p += 16) {
        if (erased(p, 16)) continue;
        if (p[8] >= NAPE_PROFILES || memcmp(p + 9, "PR2", 3) ||
            get32(p + 12) != nape_crc32(p, 12)) return false;
        uint32_t gen = get32(p + 4), seq = get32(p);
        bool match = gen == want, prev = c->profile_gen == want;
        if (!c->latest || (match != prev ? match : (int32_t)(seq - c->sequence) > 0)) {
            c->latest = a + i;
            c->profile_gen = gen;
            c->profile = p[8];
            c->sequence = seq;
        }
    }
    return true;
}

/* 設定と履歴の確定を常に一緒に行う。中断された追記は場所を再利用しない。
 * 確定済みの破損、未知の形式、読取失敗を未設定として扱わない。 */
static bool scan(struct cursor *c, uint32_t want) {
    if (nape_runtime_is_recovery() || !service_idle() ||
        nape_config_transfer_active() || service_storage_state() != OWNED)
        return false;
    struct cursor old = {.profile = NONE};
    *c = (struct cursor){.profile = NONE};
    unsigned damaged = 0;
    for (unsigned k = 0; k < 2; ++k) {
        for (unsigned off = 0; off < SECTOR; off += SIZE) {
            uint8_t r[SIZE];
            uint32_t a = FIRST + k * SECTOR + off;
            if (!board_read(a, r, SIZE)) return false;
            if (erased(r, SIZE)) {
                if (!c->free[k]) c->free[k] = a;
                continue;
            }
            if (partial(r + 8, tag) && erased(r, 8) && erased(r + 16, SIZE - 16))
                continue;
            if (memcmp(r + 8, tag, 8)) {
                if (!legacy(&old, r, a, want)) damaged |= 1u << k;
                continue;
            }
            if (erased(r + 120, 8)) continue;
            unsigned marker = marker_length(r + 24);
            memset(r + 24, 0xff, 8);
            uint32_t seq = get32(r), gen = get32(r + 4), crc = get32(r + 112);
            if (marker > 8 || !seq || crc != nape_crc32(r, 112) || get32(r + 116) != ~crc ||
                (r[20] >= NAPE_PROFILES && r[20] != NONE) ||
                (r[20] == NONE && !gen) || gen > seq ||
                (memcmp(r + 120, seal, 8) && !partial(r + 120, seal))) {
                damaged |= 1u << k;
                continue;
            }
            if (partial(r + 120, seal)) continue;
            if (seq == c->sequence ||
                (seq > c->sequence ? gen < c->generation : gen > c->generation))
                return false;
            if (seq > c->sequence) {
                c->latest = a;
                c->marker = marker;
                c->sequence = seq;
                c->generation = gen;
                c->profile_gen = get32(r + 16);
                c->profile = r[20];
                for (unsigned i = 0; i < 5; ++i)
                    memcpy(c->data + 8*i, r + 32 + 16*i, 8);
            }
        }
    }
    /* 両側を最後まで調べてから、最新の確定行に有効な予約がある場合だけ
     * 反対側の消去中断を許す。媒体の読取失敗はここまで到達させない。 */
    unsigned active = c->latest >= FIRST + SECTOR;
    if (damaged && (!c->sequence || c->marker < 4 || c->marker >= 8 ||
                    damaged != (1u << (1-active)))) return false;
    if (!c->latest) {
        c->profile = old.profile;
        c->profile_gen = old.profile_gen;
        c->latest = old.latest;
    }
    return true;
}

static bool append(struct cursor *c) {
    if (c->sequence == UINT32_MAX) return false;
    unsigned active = c->latest >= FIRST + SECTOR;
    uint32_t a = c->free[active] ? c->free[active] : c->free[1-active];
    if (!a || (c->marker >= 4 && c->marker < 8)) {
        /* PR2だけの満杯状態では安全に予約を残せない。予約が残る間は
         * 見かけの空きに追記せず、反対側の消去を最後までやり直す。 */
        if (!c->sequence || c->marker == 8) return false;
        a = FIRST + (1-active) * SECTOR;
        uint32_t guard = c->latest + 24;
        uint8_t mark[8];
        if ((c->marker < 4 && !board_write(guard, seal, 4)) ||
            !board_read(guard, mark, 8) || marker_length(mark) < 4 ||
            marker_length(mark) >= 8 || !board_erase(a) ||
            !board_write(guard + 4, seal, 4) ||
            !board_read(guard, mark, 8) || memcmp(mark, seal, 8)) return false;
    }
    uint8_t r[SIZE] = {0}, check[SIZE];
    put32(r, c->sequence + 1);
    put32(r + 4, c->generation);
    memcpy(r + 8, tag, 8);
    put32(r + 16, c->profile_gen);
    r[20] = c->profile;
    memset(r + 24, 0xff, 8);
    for (unsigned i = 0; i < 5; ++i)
        memcpy(r + 32 + 16*i, c->data + 8*i, 8);
    uint32_t crc = nape_crc32(r, 112);
    put32(r + 112, crc);
    put32(r + 116, ~crc);
    memset(r + 120, 0xff, 8);
    if (!board_read(a, check, SIZE) || !erased(check, SIZE) ||
        !board_write(a + 8, r + 8, 8) || !board_write(a, r, 8) ||
        !board_write(a + 16, r + 16, 104) ||
        !board_read(a, check, SIZE) || memcmp(r, check, SIZE)) return false;
    struct cursor actual;
    return board_write(a + 120, seal, 8) && scan(&actual, c->profile_gen) &&
           actual.latest == a && actual.sequence == c->sequence + 1 &&
           actual.profile == c->profile && actual.profile_gen == c->profile_gen &&
           actual.generation == c->generation && !memcmp(actual.data, c->data, 40);
}

bool nt_store_load(uint8_t out[40], uint32_t *generation) {
    struct cursor c;
    if (!out || !generation || !scan(&c, nape_config_generation())) return false;
    if (c.generation) memcpy(out, c.data, 40);
    *generation = c.generation;
    return true;
}
bool nt_store_save(const uint8_t data[40], uint32_t expected) {
    struct cursor c;
    if (!data || expected == UINT32_MAX || !scan(&c, nape_config_generation()) ||
        c.generation != expected) return false;
    ++c.generation;
    memcpy(c.data, data, 40);
    return append(&c);
}
int nape_profile_history_load(uint32_t generation) {
    struct cursor c;
    if (!scan(&c, generation) || c.profile == NONE ||
        c.profile_gen != generation) return -1;
    return c.profile;
}
bool nape_profile_history_save(uint8_t profile, uint32_t generation) {
    struct cursor c;
    if (profile >= NAPE_PROFILES || !scan(&c, generation)) return false;
    if (c.profile_gen == generation && c.profile == profile) return true;
    c.profile_gen = generation;
    c.profile = profile;
    return append(&c);
}
