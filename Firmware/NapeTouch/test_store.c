/* 公開の模擬NORを使い、上流の消去・書込中断と追加の読取失敗を注入する。 */
#define board_read mock_read
#define board_write mock_write
#define board_erase mock_erase
#define nape_runtime_is_recovery mock_recovery
#include "store.inc"
#undef nape_runtime_is_recovery
#undef board_erase
#undef board_write
#undef board_read
#include <stdbool.h>
#include "nt_store.h"

enum { BEGIN = USER_BASE + 5 * SECTOR, END = BEGIN + 2 * SECTOR };
static int fault = -1;
static int remaining = -1;
static int erase_cut = -1;
static int erase_bits = -1;
static bool recovery, enforce;
static uint8_t initial[sizeof flash], data[40], other[40], out[40];
static uint32_t generation;
bool nape_runtime_is_recovery(void) { return recovery; }
bool board_read(uint32_t a, void *p, size_t n) {
    if (fault >= 0 && fault-- == 0) return false;
    return mock_read(a, p, n);
}
bool board_write(uint32_t a, const void *p, size_t n) {
    assert(!enforce || (a >= BEGIN && a + n <= END));
    if (remaining >= 0) {
        if ((size_t)remaining < n) {
            assert(mock_write(a, p, (size_t)remaining));
            remaining = -1;
            return false;
        }
        remaining -= (int)n;
    }
    return mock_write(a, p, n);
}
bool board_erase(uint32_t a) {
    assert(!enforce || (a == BEGIN || a == BEGIN + SECTOR));
    if (erase_bits >= 0) {
        assert(a == BEGIN + SECTOR);
        uint32_t s = (unsigned)erase_bits;
        for (unsigned i=0; i<SECTOR; ++i) {
            s = 1664525u * s + 1013904223u;
            flash[a+i] |= (uint8_t)(s >> 24);
        }
        erase_bits = -1;
        ++erases;
        return false;
    }
    if (erase_cut >= 0) {
        assert(a == BEGIN && erase_cut <= (int)SECTOR);
        memset(flash + a, 0xff, (size_t)erase_cut);
        erase_cut = -1;
        ++erases;
        return false;
    }
    return mock_erase(a);
}
static void unchanged(void) {
    assert(!memcmp(initial, flash, BEGIN));
    assert(!memcmp(initial + END, flash + END, sizeof flash - END));
    assert(service_storage_state() == OWNED);
}
static void expect(uint32_t gen, const uint8_t *expected) {
    service_boot();
    memset(out, 0xa7, sizeof out);
    generation = UINT32_MAX;
    assert(nt_store_load(out, &generation) && generation == gen);
    if (gen) assert(!memcmp(out, expected, 40));
    else for (unsigned i=0; i<40; ++i) assert(out[i] == 0xa7);
    unchanged();
}
static void reject(uint32_t expected) {
    unsigned before = writes + erases;
    generation = 999;
    assert(!nt_store_load(out, &generation) && generation == 999);
    assert(!nt_store_save(data, expected) && !nape_profile_history_save(3, 1));
    assert(before == writes + erases);
}
static void power_loss(unsigned n, uint32_t gen, uint8_t profile) {
    memcpy(snapshot, flash, sizeof flash);
    for (unsigned i = 0; i < n; ++i) {
        memcpy(flash, snapshot, sizeof flash);
        fail_after = i;
        assert(!nt_store_save(other, gen));
        fail_after = -1;
        expect(gen, data);
        assert(nape_profile_history_load(1) == profile);
        assert(nt_store_save(other, gen));
        expect(gen+1, other);
    }
    memcpy(flash, snapshot, sizeof flash);
}
static void byte_cuts(void) {
    memcpy(snapshot, flash, sizeof flash);
    for (int i=0; i<128; ++i) {
        memcpy(flash, snapshot, sizeof flash);
        remaining = i;
        assert(!nt_store_save(other, 1));
        expect(1, data);
        assert(nape_profile_history_load(1) == 4);
        assert(nt_store_save(other, 1));
        expect(2, other);
    }
    memcpy(flash, snapshot, sizeof flash);
}
static void erase_cuts(void) {
    memcpy(snapshot, flash, sizeof flash);
    for (int i=0; i<=(int)SECTOR; ++i) {
        memcpy(flash + BEGIN, snapshot + BEGIN, 2*SECTOR);
        erase_cut = i;
        assert(!nt_store_save(other, 62) && erase_cut == -1);
        service_boot();
        assert(nt_store_load(out, &generation) && generation == 62 && !memcmp(out, data, 40));
        if (i % 127 == 0 || i == (int)SECTOR) {
            unsigned before = erases;
            fault = 2;
            assert(!nt_store_save(other, 62) && erases == before);
            fault = -1;
            assert(nape_profile_history_load(1) == 5);
            assert(nt_store_save(other, 62));
            expect(63, other);
            assert(erases == before + 1);
            /* 古い予約が残っても新しい正常行を選ぶ。完了後の破損は拒否。 */
            memset(flash + END - 128 + 28, 0xff, 4);
            expect(63, other);
            memset(flash + END - 128 + 28, 0, 4);
            flash[BEGIN + 32] ^= 1;
            reject(63);
        }
    }
    /* 反対向きも検査し、途中消去がバイト単位で揃わない場合を再現する。 */
    for (int seed=0; seed<64; ++seed) {
        memcpy(flash + BEGIN, snapshot + BEGIN + SECTOR, SECTOR);
        memcpy(flash + BEGIN + SECTOR, snapshot + BEGIN, SECTOR);
        erase_bits = seed;
        assert(!nt_store_save(other, 62) && erase_bits == -1);
        expect(62, data);
        assert(nt_store_save(other, 62));
        expect(63, other);
    }
    memcpy(flash, snapshot, sizeof flash);
    puts("合格　消去中断4097位置、逆側の不均一消去64通り、予約中の読取失敗、再消去、新設定の優先、完了後の破損拒否を確認");
}
static void legacy(uint8_t *r, uint32_t seq, uint32_t gen, uint8_t profile) {
    put32(r, seq);
    put32(r+4, gen);
    r[8]=profile;
    memcpy(r+9, "PR2", 3);
    put32(r+12, nape_crc32(r, 12));
}
int main(void) {
    memset(flash, 255, sizeof flash);
    memset(data, 0x4b, 40);
    memset(other, 0x95, 40);
    service_boot();
    reject(0);
    for (unsigned i = 0; i < USER_LEN; i += 48) {
        uint8_t n = USER_LEN - i < 48 ? USER_LEN - i : 48;
        assert(call(READ_USER, i, &n, 1).status == OK);
    }
    struct packet hash = call(SNAPSHOT_HASH, 0, NULL, 0);
    assert(hash.status == OK && call(ADOPT, 0, hash.data, 32).status == OK);
    struct nape_config c;
    uint8_t wire[NAPE_CONFIG_SIZE];
    nape_config_load(&c);
    nape_config_encode(wire, &c);
    stage(wire, false);
    reject(0);
    assert(call(0x34, 0, NULL, 0).status == OK);
    assert(nape_config_load(&c) && nape_config_generation() == 1);
    memset(flash + END, 0x8d, sizeof flash - END);
    memcpy(initial, flash, sizeof flash);
    enforce = true;
    expect(0, NULL);
    recovery = true;
    reject(0);
    recovery = false;
    unsigned before = erases;
    assert(!nt_store_save(data, UINT32_MAX) && !nt_store_save(data, 1));
    assert(nt_store_save(data, 0));
    assert(erases == before);
    expect(1, data);
    assert(!nt_store_save(other, 0));
    assert(nape_profile_history_load(1) == -1);
    for (unsigned i=0; i<128; ++i) {
        for (unsigned b=1; b<256; b<<=1) {
            flash[BEGIN+i] ^= b;
            reject(1);
            flash[BEGIN+i] ^= b;
        }
    }
    for (int i=0; i<67; ++i) {
        unsigned count = writes + erases;
        fault = i;
        assert(!nt_store_save(other, 1));
        fault = -1;
        assert(count == writes + erases);
    }
    puts("合格　未設定、世代不一致、保守・転送中、1024通りの1ビット破損、読取失敗を確認");
    memcpy(flash, initial, sizeof flash);
    for (unsigned i=0; i<2*SECTOR/16; ++i)
        legacy(flash + BEGIN + 16*i, i+1, 1, i % NAPE_PROFILES);
    expect(0, NULL);
    assert(nape_profile_history_load(1) == NAPE_PROFILES-1);
    before = writes + erases;
    assert(!nt_store_save(data, 0) && !nape_profile_history_save(1, 1));
    assert(writes + erases == before);
    memcpy(flash, initial, sizeof flash);
    legacy(flash + BEGIN, 8, 1, 4);
    legacy(flash + BEGIN + 16, 9, 2, 6);
    expect(0, NULL);
    assert(nape_profile_history_load(1) == 4);
    power_loss(4, 0, 4);
    assert(nt_store_save(data, 0));
    assert(nape_profile_history_load(1) == 4);
    power_loss(4, 1, 4);
    byte_cuts();
    assert(nape_profile_history_save(5, 1));
    expect(1, data);
    assert(nape_profile_history_load(1) == 5);
    before = erases;
    for (unsigned gen=2; gen<=62; ++gen) assert(nt_store_save(data, gen-1));
    assert(erases == before);
    expect(62, data);
    power_loss(7, 62, 5);
    erase_cuts();
    puts("合格　旧履歴だけで満杯の時の保護、再起動、書込全128位置の電断、満杯交代中断後の再試行を確認");
    before = erases;
    unsigned profile = 5;
    for (unsigned gen=63; gen<=512; ++gen) {
        put32(data, gen);
        assert(nt_store_save(data, gen-1));
        expect(gen, data);
        assert(nape_profile_history_load(1) == (int)profile);
        profile = (profile+1) % NAPE_PROFILES;
        assert(nape_profile_history_save(profile, 1));
        expect(gen, data);
        assert(nape_profile_history_load(1) == (int)profile);
    }
    assert(erases > before && nape_config_load(&c) && nape_config_generation() == 1);
    uint8_t readback[NAPE_CONFIG_SIZE];
    nape_config_encode(readback, &c);
    assert(!memcmp(wire, readback, sizeof wire));
    printf("合格　設定512世代、履歴交互保存、領域交代%u回、所有者・全設定・ペアリング等の領域不変\n", erases-before);
}
