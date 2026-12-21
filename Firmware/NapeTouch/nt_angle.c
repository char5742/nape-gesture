#include "nt_angle.h"

// 0〜90度を round(sin(度数 × π / 180) × 2^30) で算出。
// 象限を折り返して使用し、組み込み側は浮動小数点演算を使わない。
static const int32_t quadrant[91] = {
    0, 18739379, 37473049, 56195305, 74900443, 93582766, 112236583,
    130856211, 149435979, 167970228, 186453311, 204879599, 223243478, 241539355,
    259761657, 277904834, 295963357, 313931728, 331804471, 349576144, 367241333,
    384794656, 402230767, 419544355, 436730145, 453782903, 470697435, 487468587,
    504091252, 520560366, 536870912, 553017922, 568996477, 584801711, 600428808,
    615873009, 631129609, 646193961, 661061475, 675727625, 690187940, 704438018,
    718473518, 732290163, 745883746, 759250125, 772385229, 785285058, 797945680,
    810363241, 822533958, 834454122, 846120104, 857528349, 868675383, 879557810,
    890172315, 900515665, 910584710, 920376381, 929887697, 939115760, 948057759,
    956710970, 965072759, 973140576, 980911966, 988384560, 995556083, 1002424350,
    1008987269, 1015242840, 1021189159, 1026824413, 1032146887, 1037154959, 1041847103,
    1046221891, 1050277989, 1054014162, 1057429273, 1060522280, 1063292242, 1065738315,
    1067859754, 1069655912, 1071126243, 1072270298, 1073087729, 1073578288, 1073741824,
};

static int32_t sine(unsigned degrees) {
    degrees %= 360u;
    unsigned d = degrees % 180u;
    int32_t value = quadrant[d <= 90u ? d : 180u - d];
    return degrees < 180u ? value : -value;
}

// 半整数はゼロ側に丸め、静止中にちょうど半分の残差だけが動かないようにする。
static int32_t output(int64_t v, int32_t *remainder) {
    const int64_t unit = INT64_C(1) << 30;
    v += *remainder;
    int64_t magnitude = ((v < 0 ? -v : v) + unit / 2 - 1) >> 30;
    int64_t whole = v < 0 ? -magnitude : magnitude;
    *remainder = (int32_t)(v - whole * unit);
    if (whole > INT32_MAX) return INT32_MAX;
    if (whole < INT32_MIN) return INT32_MIN;
    return (int32_t)whole;
}

void nt_rotate(struct nt_angle *a, unsigned original, unsigned angle,
               int32_t *x, int32_t *y) {
    if (original < 1u || original > 4u || angle >= 360u) {
        *a = (struct nt_angle){0};
        return;
    }
    if (a->original != original || a->angle != angle) {
        unsigned difference = angle + 360u - (original - 1u) * 90u;
        *a = (struct nt_angle){
            .original = (uint8_t)original, .angle = (uint16_t)angle,
            .sine = sine(difference), .cosine = sine(difference + 90u)
        };
    }
    const int64_t dx = *x, dy = *y;
    *x = output(dx * a->cosine - dy * a->sine, &a->remainder_x);
    *y = output(dx * a->sine + dy * a->cosine, &a->remainder_y);
}
