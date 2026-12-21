#pragma once
#include <stdbool.h>
#include <stdint.h>

/* 保守処理と同じスレッドから呼ぶ。未保存は世代0で out を変更しない。
 * 読取失敗では両方とも変更しない。設定値の意味は呼出側で検査する。 */
bool nt_store_load(uint8_t out[40], uint32_t *generation);
/* 世代一致時に1件だけ追記する。失敗時は再読込して結果を確認する。 */
bool nt_store_save(const uint8_t data[40], uint32_t expected);
