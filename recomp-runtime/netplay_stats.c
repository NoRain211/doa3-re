/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "netplay_stats.h"
#include "overlay.h"

#include <stdio.h>

#include <SDL3/SDL.h>

/* The readout sits in the bottom-right corner, where a fight draws nothing:
   the life bars, portraits, timer and round marks are along the top, the
   combo and damage text below them, and the stun meter inside the life bar.
   It stays clear of them at 4:3, 16:9 and the wider shapes, where the HUD is
   kept 16:9. A frame that waited a frame or more for the other player is
   called a stall for a second, so one late pad stays readable. */
enum {
    STATS_SCALE_X100 = 200,  /* 2 px per dot, as the F3 meter */
    STATS_MARGIN = 12,       /* inside the game's own margins at every shape */
    STATS_ROW = 18,
    STALL_MS = 1000,
    HISTORY_BUCKET_MS = 125,   /* 8 buckets a second */
    SLIDING_1S_COMMITTED = 7,  /* 7 closed buckets (875 ms) + the open one (0..125 ms) = 1 s */
};

static bool enabled;

void recomp_netplay_stats_set_enabled(bool on) { enabled = on; }

static void push_history(RecompNetplayStatsMeter *meter, const RecompNetplayStatsSample *sample,
    uint8_t rollback, uint8_t stalled)
{
    const bool known = sample->ping_known && !sample->loopback;
    const uint32_t ping = known ? sample->ping_ms : 0u;
    RecompNetplayStatsPoint pt;
    pt.ping_ms = ping > 999u ? 999u : (uint16_t)ping;
    pt.rollback = rollback;
    pt.stalled = stalled;
    pt.ping_known = known ? 1u : 0u;
    meter->history[meter->history_head] = pt;
    meter->history_head = (uint8_t)((meter->history_head + 1u) % RECOMP_NETPLAY_STATS_HISTORY);
    if (meter->history_count < RECOMP_NETPLAY_STATS_HISTORY) ++meter->history_count;
}

static uint32_t sliding_1s_max(const RecompNetplayStatsMeter *meter)
{
    uint32_t best = meter->bucket_rollback;
    const unsigned n = meter->history_count < SLIDING_1S_COMMITTED
        ? meter->history_count : SLIDING_1S_COMMITTED;
    for (unsigned i = 0u; i < n; ++i) {
        const unsigned idx = (meter->history_head + RECOMP_NETPLAY_STATS_HISTORY - 1u - i) %
            RECOMP_NETPLAY_STATS_HISTORY;
        if (meter->history[idx].rollback > best) best = meter->history[idx].rollback;
    }
    return best;
}

/* Follows the session in the meter's numbers; false when none runs, which clears it. */
static bool track(RecompNetplayStatsMeter *meter, const RecompNetplayStatsSample *sample, double now_ms)
{
    if (!sample->active) {
        *meter = (RecompNetplayStatsMeter){0};
        return false;
    }
    if (sample->session != meter->session) {
        *meter = (RecompNetplayStatsMeter){0};
        meter->session = sample->session;
    }
    const bool frame_stalled = sample->window != 0u && sample->blocked_ms >= RECOMP_NETPLAY_STATS_STALL_MS;
    /* A stall that closes buckets is counted in them, not again in the new open bucket. */
    bool closed = false;
    if (meter->history_ms == 0.0) {
        meter->history_ms = now_ms;
        push_history(meter, sample, 0u, frame_stalled ? 1u : 0u);
        closed = true;
    } else if (now_ms > meter->history_ms) {
        const double elapsed = now_ms - meter->history_ms;
        if (elapsed >= (double)HISTORY_BUCKET_MS) {
            unsigned steps = (unsigned)(elapsed / (double)HISTORY_BUCKET_MS);
            if (steps >= RECOMP_NETPLAY_STATS_HISTORY) {
                steps = RECOMP_NETPLAY_STATS_HISTORY;
                meter->history_ms = now_ms;
            } else {
                meter->history_ms += (double)steps * (double)HISTORY_BUCKET_MS;
            }
            /* The closing bucket keeps its own stall; skipped buckets are stalled only
               when this frame's wait spans them. */
            push_history(meter, sample, meter->bucket_rollback,
                (meter->bucket_stalled != 0u || frame_stalled) ? 1u : 0u);
            for (unsigned i = 1u; i < steps; ++i)
                push_history(meter, sample, 0u, frame_stalled ? 1u : 0u);
            meter->bucket_rollback = 0u;
            meter->bucket_stalled = 0u;
            closed = true;
        }
    }
    /* After any bucket rolls over, so a rewind seen on the boundary counts in the new one. */
    if (sample->rewinds != meter->seen) {
        meter->seen = sample->rewinds;
        meter->last = sample->rewound;
        const uint8_t clamped = sample->rewound > 255u ? 255u : (uint8_t)sample->rewound;
        if (clamped > meter->bucket_rollback) meter->bucket_rollback = clamped;
    }
    if (frame_stalled) {
        meter->stall_ms = now_ms;
        meter->stall_seen = true;
        if (!closed) meter->bucket_stalled = 1u;
    }
    meter->most = sliding_1s_max(meter);
    return true;
}

static void format_lines(RecompNetplayStatsMeter *meter, const RecompNetplayStatsSample *sample, double now_ms)
{
    if (!sample->ping_known || sample->loopback)
        snprintf(meter->line[0], sizeof meter->line[0], "PING -- MS");
    else if (sample->jitter_ms > 0u)
        snprintf(meter->line[0], sizeof meter->line[0], "PING %3u+-%u MS", sample->ping_ms, sample->jitter_ms);
    else
        snprintf(meter->line[0], sizeof meter->line[0], "PING %3u MS", sample->ping_ms);
    if (sample->window != 0u)
        snprintf(meter->line[1], sizeof meter->line[1], "DELAY %u F WIN %u F", sample->delay, sample->window);
    else
        snprintf(meter->line[1], sizeof meter->line[1], "LOCKSTEP");
    snprintf(meter->line[2], sizeof meter->line[2], "ROLLBACK %u/%u", meter->last, meter->most);
    const bool stalled = meter->stall_seen && now_ms - meter->stall_ms < (double)STALL_MS;
    if (sample->loopback) {
        snprintf(meter->line[3], sizeof meter->line[3], "NET TEST");
        meter->status_colour = 0xffa8b8d8u;
    } else {
        snprintf(meter->line[3], sizeof meter->line[3], "NET %s %s",
            stalled ? "STALL" : "OK", sample->relay ? "RELAY" : "P2P");
        meter->status_colour = stalled ? 0xffffd24au : 0xff88e088u;
    }
    meter->count = RECOMP_NETPLAY_STATS_LINES;
}

unsigned recomp_netplay_stats_frame(RecompNetplayStatsMeter *meter,
    const RecompNetplayStatsSample *sample, double now_ms)
{
    if (!track(meter, sample, now_ms)) return 0u;
    format_lines(meter, sample, now_ms);
    return meter->count;
}

void recomp_netplay_stats_overlay(const RecompD3dPresenterTarget *target)
{
    static RecompNetplayStatsMeter meter;
    /* Sample with the readout off too: a session that ends clears the meter, and
       turning the row on mid-session shows this session's numbers, not the last one's. */
    RecompNetplayStatsSample sample;
    (void)recomp_netplay_session_stats(&sample);
    const unsigned count = recomp_netplay_stats_frame(&meter, &sample, (double)SDL_GetTicksNS() / 1e6);
    if (!enabled || count == 0u) return;
    const float scale = (float)STATS_SCALE_X100 / 100.0f;
    float width = 0.0f;
    for (unsigned i = 0u; i < count; ++i) {
        const float line = recomp_overlay_text_width(meter.line[i], scale);
        if (line > width) width = line;
    }
    const float x = 640.0f - (float)STATS_MARGIN - width - 6.0f;
    const float height = (float)(count * STATS_ROW) + 6.0f;
    const float y = 480.0f - (float)STATS_MARGIN - height;
    recomp_overlay_rect(x, y, width + 12.0f, height, 0xb0000000u);
    for (unsigned i = 0u; i < count; ++i) {
        const uint32_t colour = i + 1u == count ? meter.status_colour : 0xffffffffu;
        recomp_overlay_text(x + 6.0f, y + 3.0f + (float)(i * STATS_ROW), scale, colour, meter.line[i]);
    }
    recomp_overlay_submit(target, recomp_overlay_display_aspect());
}
