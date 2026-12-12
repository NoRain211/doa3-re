#include "dsound_hrtf.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int ok, const char *what)
{
    if (!ok) {
        fprintf(stderr, "FAIL dsound hrtf: %s\n", what);
        exit(1);
    }
}

/* Scalar reference for the vectorized filter: tap(k) reads history k+delay back. */
static float ref_tap(const float *hist, uint32_t head, const int8_t *ear, int delay)
{
    float sum = 0.0f;
    if (!ear) return sum;
    for (int k = 0; k < RECOMP_HRTF_TAPS; ++k) {
        const uint8_t t = (uint8_t)ear[k];
        const int e = (t >> 4) & 7, m = t & 15;
        float g = (float)(e ? (16 + m) << e : m) / (e ? 4096.0f : 2048.0f);
        if (t & 0x80u) g = -g;
        sum += g * hist[(head - (uint32_t)(k + delay)) % RECOMP_HRTF_HISTORY];
    }
    return sum;
}

int main(void)
{
    static uint8_t bank[2222 * 32], map[61 * 31 * 2];
    float azimuth, elevation;

    recomp_hrtf_angles(1.0f, 0.0f, 0.0f, &azimuth, &elevation);
    check(azimuth == 90.0f && elevation == 0.0f, "right");
    recomp_hrtf_angles(-1.0f, 0.0f, 1.0f, &azimuth, &elevation);
    check(azimuth == -45.0f, "front left diagonal");
    recomp_hrtf_angles(0.0f, 0.0f, -1.0f, &azimuth, &elevation);
    check(azimuth == 180.0f, "behind");
    recomp_hrtf_angles(0.0f, -1.0f, 0.0f, &azimuth, &elevation);
    check(azimuth == 0.0f && elevation == -90.0f, "below");

    /* Azimuth 30 at elevation 0 is map row 10, column 15; point it at pair 4. */
    map[2 * (10 * 31 + 15)] = 8;
    bank[8 * 32] = 64;       /* ear0 tap 0 */
    bank[8 * 32 + 31] = 3;   /* ear0 delay byte */
    bank[9 * 32 + 2] = 32;   /* ear1 tap 2 */
    RecompHrtfFilter right = recomp_hrtf_lookup(bank, map, 30.0f, 0.0f);
    check(right.left == (const int8_t *)bank + 8 * 32 && right.delay == 3, "right-side source delays left ear");
    RecompHrtfFilter left = recomp_hrtf_lookup(bank, map, -31.0f, 0.0f);
    check(left.left == right.right && left.right == right.left && left.delay == -3, "left side mirrors ears");

    /* A 48 kHz impulse comes out as each ear's taps, the far ear delayed. */
    RecompHrtfVoice voice;
    memset(&voice, 0, sizeof voice);
    voice.filter = voice.rendered = right;
    int16_t input[8] = {0, 27100};
    float out[16];
    float mono[8];
    check(recomp_hrtf_render(&voice, input, 8, 48000, out, mono, 8) == 8, "frame count");
    /* Output n is input n-1 (interpolation latency). Tap 64 is 1/16, 32 is 1/64. */
    check(out[2 * 2] == 0.0f && fabsf(out[2 * 5] - 27100.0f / 32768.0f / 16.0f) < 0.000001f,
        "left: tap 0 after 3-sample delay");
    check(fabsf(out[2 * 4 + 1] - 27100.0f / 32768.0f / 64.0f) < 0.000001f, "right: tap 2, undelayed");
    check(mono[1] == 0.0f && fabsf(mono[2] - 27100.0f / 32768.0f) < 0.000001f, "mono send is the unfiltered signal");

    /* 24 kHz input doubles the frame count. */
    memset(&voice, 0, sizeof voice);
    voice.filter = voice.rendered = right;
    check(recomp_hrtf_render(&voice, input, 8, 24000, out, NULL, 8) == 8, "upsampled pieces stop at capacity");

    /* Tap bytes as the APU reads them back (xemu PR #3105). */
    static const struct { uint8_t byte; float gain; } taps[] = {
        {0x7f, 31.0f / 32.0f}, {0x40, 1.0f / 16.0f}, {0x20, 1.0f / 64.0f},
        {0x01, 1.0f / 2048.0f}, {0x81, -1.0f / 2048.0f}, {0xc0, -1.0f / 16.0f}};
    for (int i = 0; i < 8; ++i) input[i] = 32767;
    for (size_t t = 0; t < sizeof taps / sizeof taps[0]; ++t) {
        const int8_t ear[32] = {(int8_t)taps[t].byte};
        memset(&voice, 0, sizeof voice);
        voice.filter = voice.rendered = (RecompHrtfFilter){(const int8_t *)ear, (const int8_t *)ear, 0};
        check(recomp_hrtf_render(&voice, input, 8, 48000, out, NULL, 8) == 8 &&
            fabsf(out[14] - taps[t].gain * 32767.0f / 32768.0f) < 0.000001f, "tap format");
    }

    /* Taps sum without normalization: two 1/16 taps pass 1/8. */
    const int8_t two[32] = {0x40, 0x40};
    memset(&voice, 0, sizeof voice);
    voice.filter = voice.rendered = (RecompHrtfFilter){two, two, 0};
    check(recomp_hrtf_render(&voice, input, 8, 48000, out, NULL, 8) == 8 &&
        fabsf(out[14] - 32767.0f / 32768.0f / 8.0f) < 0.000001f, "taps are not normalized");
    /* Full 31 taps, delays on both ears, crossfade and history wraparound over
       two calls, against the scalar reference. */
    {
        int8_t a_l[32], a_r[32], b_l[32], b_r[32];
        for (int k = 0; k < 31; ++k) {
            a_l[k] = (int8_t)(((k & 1) ? 0x80 : 0) | ((k % 6) << 4) | ((k * 3 + 1) & 15));
            a_r[k] = (int8_t)(((k & 2) ? 0x80 : 0) | (((k + 2) % 6) << 4) | ((k * 5 + 3) & 15));
            b_l[k] = (int8_t)((((k + 1) & 1) ? 0x80 : 0) | (((k + 1) % 6) << 4) | ((k * 7 + 2) & 15));
            b_r[k] = (int8_t)(((k & 4) ? 0x80 : 0) | (((k + 3) % 6) << 4) | ((k * 11 + 5) & 15));
        }
        int16_t src[220];
        for (int i = 0; i < 220; ++i)
            src[i] = (int16_t)(18000.0 * sin(2.0 * 3.14159265358979 * 1370.0 * i / 22050.0) +
                6000.0 * cos(2.0 * 3.14159265358979 * 4120.0 * i / 22050.0));
        RecompHrtfVoice fast;
        memset(&fast, 0, sizeof fast);
        fast.rendered = (RecompHrtfFilter){a_l, a_r, 17};
        fast.filter = (RecompHrtfFilter){b_l, b_r, -13};
        float got[2 * 512], got_mono[512];
        const uint32_t n1 = recomp_hrtf_render(&fast, src, 40, 22050, got, got_mono, 100);
        const uint32_t n2 = recomp_hrtf_render(&fast, src + 40, 180, 22050,
            got + 2u * n1, got_mono + n1, 512u - n1);
        check(n1 + n2 > 350, "reference run length");

        /* Mirror the render's own interpolation and crossfade schedule. */
        float hist[RECOMP_HRTF_HISTORY] = {0};
        float previous = 0.0f;
        uint32_t head = 0u, w = 0u, c = 0u;
        double phase = 0.0;
        const double step = 22050.0 / RECOMP_HRTF_RATE;
        for (uint32_t pass = 0; pass < 2; ++pass) {
            const uint32_t end_c = pass == 0 ? 40u : 220u, end_w = pass == 0 ? n1 : n1 + n2;
            const double span = (((pass == 0 ? 40.0 : 180.0)) - phase) / step;
            const uint32_t total = (uint32_t)(span > 0.0 ? span : 0.0) + 1u;
            const uint32_t first = w;
            const RecompHrtfFilter to = fast.filter;
            const RecompHrtfFilter old = {a_l, a_r, 17};
            while (c < end_c && w < end_w) {
                if (phase >= 1.0) { previous = src[c++]; phase -= 1.0; continue; }
                head = (head + 1u) % RECOMP_HRTF_HISTORY;
                hist[head] = previous + (float)phase * ((float)src[c] - previous);
                phase += step;
                float l = ref_tap(hist, head, to.left, to.delay > 0 ? to.delay : 0);
                float r = ref_tap(hist, head, to.right, to.delay < 0 ? -to.delay : 0);
                if (pass == 0) {
                    const uint32_t i = w - first;
                    const float mix = (float)(i + 1u) / (float)(total > i ? total : i + 1u);
                    l = l * mix + ref_tap(hist, head, old.left, old.delay > 0 ? old.delay : 0) * (1.0f - mix);
                    r = r * mix + ref_tap(hist, head, old.right, old.delay < 0 ? -old.delay : 0) * (1.0f - mix);
                }
                check(fabsf(got[2u * w] - l / 32768.0f) < 0.00001f, "reference left");
                check(fabsf(got[2u * w + 1u] - r / 32768.0f) < 0.00001f, "reference right");
                check(fabsf(got_mono[w] - hist[head] / 32768.0f) < 0.00001f, "reference mono");
                ++w;
            }
            while (c < end_c) { previous = src[c++]; phase -= 1.0; }
        }
        check(w == n1 + n2, "reference frame count");
    }
    puts("PASS dsound hrtf angles, lookup, mirroring, delay, render");
    return 0;
}
