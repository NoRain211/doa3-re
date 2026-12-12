#include "dsound_hrtf.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define RECOMP_HRTF_SSE2 1
#include <emmintrin.h>
#elif defined(__ARM_NEON) || defined(__aarch64__)
#define RECOMP_HRTF_NEON 1
#include <arm_neon.h>
#endif

void recomp_hrtf_angles(float x, float y, float z, float *azimuth, float *elevation)
{
    /* 0x001C9DA1: piecewise ratio approximations, not atan2/asin. */
    float h = sqrtf(x * x + z * z), ax = fabsf(x), az = fabsf(z), ay = fabsf(y);
    float a = 0.0f, e;

    if (h != 0.0f) {
        a = az > ax ? 45.0f * ax / az : 90.0f - 45.0f * az / ax;
        if (z < 0.0f) a = 180.0f - a;
        if (x < 0.0f) a = -a;
    }
    if (h == 0.0f && ay == 0.0f) e = 0.0f;
    else e = ay < h ? 45.0f * ay / h : 90.0f - 45.0f * h / ay;
    *azimuth = a;
    *elevation = y < 0.0f ? -e : e;
}

/* 0x001C96C0: x87 FISTP of t - 0.5 (round to nearest even), then +1 when negative. */
static int quantize(float t)
{
    int value = (int)nearbyintf(t - 0.5f);
    return value < 0 ? value + 1 : value;
}

RecompHrtfFilter recomp_hrtf_lookup(const uint8_t *bank, const uint8_t *map,
    float azimuth, float elevation)
{
    /* 0x001CB509 with fold_rear = 0. */
    int e = 6 * (quantize(elevation + (elevation >= 0.0f ? 3.0f : -3.0f)) / 6);
    int a = 0;
    if (e < -90 || e > 90) e = 0;
    if (abs(e) != 90) {
        int step = abs(e) > 60 ? 12 : abs(e) > 30 ? 6 : 3;
        a = step * (quantize(fabsf(azimuth) + step / 2.0f) / step);
        if (a < 0 || a > 180) a = 0;
    }
    const uint8_t *entry = map + 2 * ((a / 3) * 31 + (e + 90) / 6);
    const int8_t *ear0 = (const int8_t *)bank + 32 * (entry[0] | entry[1] << 8);
    /* 0x001CA4D4: the canonical record's delay byte, negated with the ears. */
    if (azimuth >= 0.0f) return (RecompHrtfFilter){ear0, ear0 + 32, ear0[31]};
    return (RecompHrtfFilter){ear0 + 32, ear0, -ear0[31]};
}

/* DSOUND uploads the table bytes unchanged (0x001CA481). The APU reads each
   tap as sign, 3-bit exponent and 4-bit mantissa, 1/2048 to 31/32, and sums
   them without normalization: hardware readback in xemu PR #3105 (0x40 is
   1/16, 0x7F 31/32, 0x81 -1/2048). The game's table agrees: no tap byte is
   0xF0-0xFF, which two's complement would need for small negatives. */
#define TAP(v) (((v) & 0x80 ? -1.0f : 1.0f) * ((v) & 0x70 \
    ? (float)((16 + ((v) & 15)) << ((v) >> 4 & 7)) / 4096.0f : (float)((v) & 15) / 2048.0f))
#define TAP4(v) TAP(v), TAP((v) + 1), TAP((v) + 2), TAP((v) + 3)
#define TAP16(v) TAP4(v), TAP4((v) + 4), TAP4((v) + 8), TAP4((v) + 12)
#define TAP64(v) TAP16(v), TAP16((v) + 16), TAP16((v) + 32), TAP16((v) + 48)
static const float tap_gain[256] = {TAP64(0), TAP64(64), TAP64(128), TAP64(192)};

/* Taps are stored reversed, so each ear is one contiguous forward dot product
   against a mirrored history ring. Slot 31 pads to 32 floats. */
static void decode_taps(const int8_t *ear, float out[32])
{
    for (int k = 0; k < RECOMP_HRTF_TAPS; ++k) out[RECOMP_HRTF_TAPS - 1 - k] = tap_gain[(uint8_t)ear[k]];
    out[RECOMP_HRTF_TAPS] = 0.0f;
}

static float dot32(const float *hist, const float *taps)
{
#if defined(RECOMP_HRTF_SSE2)
    __m128 acc0 = _mm_setzero_ps();
    __m128 acc1 = _mm_setzero_ps();
    for (int i = 0; i < 32; i += 8) {
        acc0 = _mm_add_ps(acc0, _mm_mul_ps(_mm_loadu_ps(hist + i), _mm_loadu_ps(taps + i)));
        acc1 = _mm_add_ps(acc1, _mm_mul_ps(_mm_loadu_ps(hist + i + 4), _mm_loadu_ps(taps + i + 4)));
    }
    __m128 sum = _mm_add_ps(acc0, acc1);
    sum = _mm_add_ps(sum, _mm_movehl_ps(sum, sum));
    sum = _mm_add_ss(sum, _mm_shuffle_ps(sum, sum, 1));
    return _mm_cvtss_f32(sum);
#elif defined(RECOMP_HRTF_NEON)
    float32x4_t acc0 = vdupq_n_f32(0.0f);
    float32x4_t acc1 = vdupq_n_f32(0.0f);
    for (int i = 0; i < 32; i += 8) {
        acc0 = vmlaq_f32(acc0, vld1q_f32(hist + i), vld1q_f32(taps + i));
        acc1 = vmlaq_f32(acc1, vld1q_f32(hist + i + 4), vld1q_f32(taps + i + 4));
    }
    float32x4_t sum = vaddq_f32(acc0, acc1);
    float32x2_t pair = vadd_f32(vget_low_f32(sum), vget_high_f32(sum));
    return vget_lane_f32(vpadd_f32(pair, pair), 0);
#else
    float sum = 0.0f;
    for (int i = 0; i < RECOMP_HRTF_TAPS; ++i) sum += hist[i] * taps[i];
    return sum;
#endif
}

typedef struct PreparedFilter {
    float left[32], right[32];
    int left_delay, right_delay;
    bool has_left, has_right;
} PreparedFilter;

static void prepare_filter(const RecompHrtfFilter *filter, PreparedFilter *out)
{
    out->has_left = filter->left != NULL;
    out->has_right = filter->right != NULL;
    out->left_delay = filter->delay > 0 ? filter->delay : 0;
    out->right_delay = filter->delay < 0 ? -filter->delay : 0;
    if (out->has_left) decode_taps(filter->left, out->left);
    if (out->has_right) decode_taps(filter->right, out->right);
}

/* hist holds the ring twice, so the 32-float window never wraps. */
static float convolve_ear(const float *hist, uint32_t head, const float *taps, int delay)
{
    const uint32_t base = (head - (uint32_t)delay - (RECOMP_HRTF_TAPS - 1u)) & (RECOMP_HRTF_HISTORY - 1u);
    return dot32(hist + base, taps);
}

static void eval_filter(const float *hist, uint32_t head, const PreparedFilter *filter, float *left, float *right)
{
    *left = filter->has_left ? convolve_ear(hist, head, filter->left, filter->left_delay) : 0.0f;
    *right = filter->has_right ? convolve_ear(hist, head, filter->right, filter->right_delay) : 0.0f;
}

uint32_t recomp_hrtf_render(RecompHrtfVoice *voice, const int16_t *input,
    uint32_t input_frames, uint32_t source_rate, float *out, float *mono, uint32_t out_frames)
{
    const double step = (double)source_rate / RECOMP_HRTF_RATE;
    const RecompHrtfFilter *from_raw = &voice->rendered, *to_raw = &voice->filter;
    const int fade = from_raw->left != to_raw->left || from_raw->right != to_raw->right ||
        from_raw->delay != to_raw->delay;
    const double span = (input_frames - voice->phase) / step;
    const uint32_t total = (uint32_t)(span > 0.0 ? span : 0.0) + 1u;
    uint32_t written = 0u, consumed = 0u;
    PreparedFilter to, from;

    prepare_filter(to_raw, &to);
    if (fade) prepare_filter(from_raw, &from);

    float hist[2 * RECOMP_HRTF_HISTORY];
    memcpy(hist, voice->history, sizeof voice->history);
    memcpy(hist + RECOMP_HRTF_HISTORY, voice->history, sizeof voice->history);
    const float inv_scale = 1.0f / 32768.0f;

    /* Linear interpolation between the previous and next source sample. */
    while (consumed < input_frames && written < out_frames) {
        if (voice->phase >= 1.0) {
            voice->previous = input[consumed++];
            voice->phase -= 1.0;
            continue;
        }
        float next = input[consumed];
        const uint32_t head = (voice->head + 1u) & (RECOMP_HRTF_HISTORY - 1u);
        const float sample = voice->previous + (float)voice->phase * (next - voice->previous);
        voice->head = head;
        hist[head] = sample;
        hist[head + RECOMP_HRTF_HISTORY] = sample;
        voice->phase += step;

        float left, right;
        eval_filter(hist, head, &to, &left, &right);
        if (fade) {
            float old_left, old_right;
            float mix = (float)(written + 1u) / (float)(total > written ? total : written + 1u);
            eval_filter(hist, head, &from, &old_left, &old_right);
            left = left * mix + old_left * (1.0f - mix);
            right = right * mix + old_right * (1.0f - mix);
        }
        out[2u * written] = left * inv_scale;
        out[2u * written + 1u] = right * inv_scale;
        if (mono) mono[written] = sample * inv_scale;
        ++written;
    }
    if (written > 0u) memcpy(voice->history, hist, sizeof voice->history);
    while (consumed < input_frames) voice->previous = input[consumed++], voice->phase -= 1.0;
    voice->rendered = voice->filter;
    return written;
}
