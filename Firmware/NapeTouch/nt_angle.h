#ifndef NAPE_NT_ANGLE_H
#define NAPE_NT_ANGLE_H

#include <stdint.h>

// 使用開始時と手動設定を解除したときにゼロ初期化する。
struct nt_angle {
    int32_t cosine, sine;
    int32_t remainder_x, remainder_y;
    uint16_t angle;
    uint8_t original;
};

// 右と下を正とする。originalは入力エンジンが適用済みの向き（1〜4）。
// angleはその向きからの追加角でなく、設置角の絶対値（時計回り0〜359度）。
void nt_rotate(struct nt_angle *a, unsigned original, unsigned angle,
               int32_t *x, int32_t *y);

#endif
