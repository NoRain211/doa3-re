#include "netplay.h"
#include "netplay_wire.h"

#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define sleep_ms(ms) Sleep(ms)
#else
#include <unistd.h>
#define sleep_ms(ms) usleep((ms) * 1000u)
#endif

static int failures;

static void check(const char *name, bool passed)
{
    if (!passed) {
        fprintf(stderr, "FAIL %s\n", name);
        ++failures;
    }
}

static RecompInputGamepad pad(uint16_t buttons, int16_t thumb)
{
    RecompInputGamepad value;
    memset(&value, 0, sizeof value);
    value.buttons = buttons;
    value.analog_buttons[3] = 0xffu;
    value.thumb_ly = thumb;
    return value;
}

int main(void)
{
    static RecompRollbackSession a, b;
    static RecompNetplay net_a, net_b;
    uint8_t packet[RECOMP_NETPLAY_MAX_PACKET];

    recomp_rollback_init(&a, 0u);
    recomp_rollback_init(&b, 0u);
    for (uint16_t i = 0u; i < 5u; ++i) {
        const RecompInputGamepad value = pad(i, (int16_t)(-0x2000 - 1000 * i));
        recomp_rollback_add_local(&a, &value);
    }
    size_t size = recomp_netplay_encode(&net_a, &a, -3, packet);
    check("encode size", size == RECOMP_NETPLAY_HEADER_BYTES + 5u * RECOMP_NETPLAY_PAD_BYTES);
    check("truncated rejected", !recomp_netplay_decode(&net_b, &b, packet, size - 1u));
    packet[0] ^= 1u;
    check("bad magic rejected", !recomp_netplay_decode(&net_b, &b, packet, size));
    packet[0] ^= 1u;
    check("decode", recomp_netplay_decode(&net_b, &b, packet, size));
    check("pads arrive", b.remote_count == 5u && b.remote[4].buttons == 4u &&
        b.remote[4].thumb_ly == -0x2000 - 4000 && b.remote[4].analog_buttons[3] == 0xffu);
    check("advantage arrives", net_b.peer_advantage == -3 && net_b.peer_seen);
    check("duplicate ignored", recomp_netplay_decode(&net_b, &b, packet, size) && b.remote_count == 5u);

    // The ack trims what the next packet repeats.
    size = recomp_netplay_encode(&net_b, &b, 0, packet);
    check("ack decode", recomp_netplay_decode(&net_a, &a, packet, size) && net_a.peer_ack == 5u);
    check("acked pads not resent",
        recomp_netplay_encode(&net_a, &a, 0, packet) == RECOMP_NETPLAY_HEADER_BYTES);
    check("ack beyond our pads rejected", (packet[8] = 9u, !recomp_netplay_decode(&net_b, &b, packet,
        RECOMP_NETPLAY_HEADER_BYTES)));

    // Desync checks: each packet carries the newest; a side compares the frames it also hashed.
    memset(&net_a, 0, sizeof net_a);
    memset(&net_b, 0, sizeof net_b);
    uint64_t mine = 0u;
    size = recomp_netplay_encode(&net_a, &a, 0, packet);
    check("no check yet", recomp_netplay_decode(&net_b, &b, packet, size) && net_b.peer_check_frame == 0u &&
        !recomp_netplay_own_check(&net_b, &mine));
    for (uint32_t frame = 30u; frame <= 300u; frame += 30u)
        recomp_netplay_add_check(&net_a, frame, 0x0123456789abcdefull * frame);
    size = recomp_netplay_encode(&net_a, &a, 0, packet);
    check("check decode", recomp_netplay_decode(&net_b, &b, packet, size) && net_b.peer_check_frame == 300u &&
        net_b.peer_check_hash == 0x0123456789abcdefull * 300u);
    check("peer ahead waits", !recomp_netplay_own_check(&net_b, &mine));
    recomp_netplay_add_check(&net_b, 270u, 0x0123456789abcdefull * 270u);
    recomp_netplay_add_check(&net_b, 300u, 0x0123456789abcdefull * 300u);
    check("same hash", recomp_netplay_own_check(&net_b, &mine) && mine == net_b.peer_check_hash);
    check("older check ignored", (net_a.check_count = 9u, size = recomp_netplay_encode(&net_a, &a, 0, packet),
        recomp_netplay_decode(&net_b, &b, packet, size) && net_b.peer_check_frame == 300u));
    net_b.check_hashes[1] ^= 1u << 20;
    check("desync found", recomp_netplay_own_check(&net_b, &mine) && mine != net_b.peer_check_hash);
    // A check that has left the ring compares with nothing.
    for (uint32_t frame = 330u; frame <= 540u; frame += 30u) recomp_netplay_add_check(&net_b, frame, 0u);
    check("forgotten check", !recomp_netplay_own_check(&net_b, &mine));

    // Frame wait: a side 4 frames ahead waits 2, then backs off.
    memset(&net_a, 0, sizeof net_a);
    for (unsigned i = 0u; i < RECOMP_NETPLAY_SYNC_FRAMES; ++i) net_a.peer_samples[i] = -2;
    net_a.peer_count = RECOMP_NETPLAY_SYNC_FRAMES;
    uint32_t waited = 0u;
    for (unsigned i = 0u; i < RECOMP_NETPLAY_SYNC_FRAMES; ++i) waited += recomp_netplay_wait_frames(&net_a, 2);
    check("ahead side waits", waited == 2u);
    check("cooldown", recomp_netplay_wait_frames(&net_a, 2) == 0u);
    memset(&net_b, 0, sizeof net_b);
    for (unsigned i = 0u; i < RECOMP_NETPLAY_SYNC_FRAMES; ++i) net_b.peer_samples[i] = 2;
    net_b.peer_count = RECOMP_NETPLAY_SYNC_FRAMES;
    waited = 0u;
    for (unsigned i = 0u; i < 2u * RECOMP_NETPLAY_SYNC_FRAMES; ++i) waited += recomp_netplay_wait_frames(&net_b, -2);
    check("behind side never waits", waited == 0u);
    memset(&net_b, 0, sizeof net_b);
    for (unsigned i = 0u; i < RECOMP_NETPLAY_SYNC_FRAMES; ++i) net_b.peer_samples[i] = INT32_MIN;
    net_b.peer_count = RECOMP_NETPLAY_SYNC_FRAMES;
    waited = 0u;
    for (unsigned i = 0u; i < RECOMP_NETPLAY_SYNC_FRAMES; ++i) waited += recomp_netplay_wait_frames(&net_b, INT32_MAX);
    check("hostile advantage is capped", waited == RECOMP_ROLLBACK_WINDOW);

    // Frame sync spreads a wait over the frames that follow: one frame's wait
    // drains in SLEW frames, never as one held frame.
    const uint64_t interval_ns = 1000000000u / 60u;
    uint64_t slew = 0u, slew_total = 0u, slew_step = 0u;
    for (unsigned i = 0u; i < RECOMP_NETPLAY_SLEW_FRAMES - 1u; ++i) {
        slew_step = recomp_netplay_slew_step(&slew, i == 0u ? 1u : 0u, interval_ns);
        slew_total += slew_step;
    }
    check("wait spans four frames", slew != 0u);
    slew_total += recomp_netplay_slew_step(&slew, 0u, interval_ns);
    check("wait drains in four frames", slew == 0u && slew_total == interval_ns);
    // A frame's grid advance is interval plus its step, which stays within
    // interval + interval / SLEW.
    const uint64_t frame_ticks = 4u * 250u;
    const uint32_t slew_frames = 2u * RECOMP_NETPLAY_SLEW_FRAMES; // a two-frame wait's drain
    uint64_t grid = 0u;
    bool bounded = true;
    slew = 0u;
    for (unsigned i = 0u; i < slew_frames; ++i) {
        const uint64_t advance =
            frame_ticks + recomp_netplay_slew_step(&slew, i == 0u ? 2u : 0u, frame_ticks);
        grid += advance;
        if (advance > frame_ticks + frame_ticks / RECOMP_NETPLAY_SLEW_FRAMES) bounded = false;
    }
    check("grid advance bounded", bounded && slew == 0u && grid == (slew_frames + 2u) * frame_ticks);
    // Two frames of wait add exactly two frames of time, and every wait drains
    // inside the cooldown it sets, so a side cannot stay permanently slow.
    bool drains_in_cooldown = true;
    for (uint32_t frames = 1u; frames <= RECOMP_ROLLBACK_WINDOW; ++frames) {
        memset(&net_a, 0, sizeof net_a);
        for (unsigned i = 0u; i < RECOMP_NETPLAY_SYNC_FRAMES; ++i) {
            net_a.peer_samples[i] = -(int32_t)frames;
            net_a.local_samples[i] = (int32_t)frames;
        }
        net_a.local_count = net_a.peer_count = RECOMP_NETPLAY_SYNC_FRAMES;
        const uint32_t frames_wait = recomp_netplay_wait_frames(&net_a, (int32_t)frames);
        uint32_t used = 0u;
        uint64_t drained = 0u;
        slew = 0u;
        do {
            drained += recomp_netplay_slew_step(&slew, used == 0u ? frames_wait : 0u, interval_ns);
            ++used;
        } while (slew != 0u);
        if (frames_wait != frames || drained != (uint64_t)frames * interval_ns ||
            used > frames * RECOMP_NETPLAY_SLEW_FRAMES ||
            used > net_a.cooldown || net_a.cooldown < frames * RECOMP_NETPLAY_SLEW_FRAMES)
            drains_in_cooldown = false;
    }
    check("slew drains within the cooldown", drains_in_cooldown);
    // The quarter-frame step cannot round to zero, not even for a one-tick frame.
    slew = 0u;
    check("slew step never zero", recomp_netplay_slew_step(&slew, 1u, 1u) == 1u && slew == 0u &&
        recomp_netplay_slew_step(&slew, 1u, interval_ns) > 0u);

    // Sub-frame sync: nothing before 16 samples on both sides, then a lead past a quarter frame.
    {
        enum { M = RECOMP_NETPLAY_MICRO_SYNC_FRAMES };
        static RecompNetplay sub;
        const uint64_t half = interval_ns / 2u;
        uint64_t early = 0u;
        memset(&sub, 0, sizeof sub);
        sub.peer_count = M;
        for (unsigned i = 0u; i < M - 1u; ++i) early += recomp_netplay_sync_slew(&sub, 1, interval_ns);
        check("no sync before 16 local samples", early == 0u);
        memset(&sub, 0, sizeof sub);
        for (unsigned i = 0u; i < M; ++i) early += recomp_netplay_sync_slew(&sub, 1, interval_ns);
        sub.peer_count = M - 1u;
        early += recomp_netplay_sync_slew(&sub, 1, interval_ns);
        check("no sync before 16 peer samples", early == 0u);
        // One advantage over 16 frames is half a frame of lead: 8 steps to drain, then 16 + 8 frames of cooldown.
        memset(&sub, 0, sizeof sub);
        sub.peer_count = M;
        uint64_t lead = 0u, during = 0u;
        for (unsigned i = 0u; i < M; ++i) lead += recomp_netplay_sync_slew(&sub, 1, interval_ns);
        check("sub-frame lead is half a frame", lead == half && sub.cooldown == M + 8u);
        for (unsigned i = 0u; i < M + 8u; ++i) during += recomp_netplay_sync_slew(&sub, 1, interval_ns);
        check("cooldown holds the lead", during == 0u && sub.cooldown == 0u);
        // A lead under a quarter frame is ignored: 7 of 16 samples is 7/32 of a frame.
        memset(&sub, 0, sizeof sub);
        sub.peer_count = M;
        uint64_t dead = 0u;
        for (unsigned i = 0u; i < M; ++i) dead += recomp_netplay_sync_slew(&sub, i < 7u ? 1 : 0, interval_ns);
        check("quarter-frame deadband", dead == 0u && sub.cooldown == 0u);
        // Behind the peer never syncs.
        memset(&sub, 0, sizeof sub);
        sub.peer_count = M;
        for (unsigned i = 0u; i < M; ++i) sub.peer_samples[i] = 1;
        uint64_t behind = 0u;
        for (unsigned i = 0u; i < M; ++i) behind += recomp_netplay_sync_slew(&sub, 0, interval_ns);
        check("behind peer never syncs", behind == 0u && sub.cooldown == 0u);
        // An extreme advantage caps at the rollback window, even at a very long interval.
        const uint64_t caps[] = {interval_ns, UINT64_MAX / 8u};
        bool capped = true;
        for (size_t c = 0u; c < sizeof caps / sizeof *caps; ++c) {
            memset(&sub, 0, sizeof sub);
            sub.peer_count = M;
            uint64_t cap_lead = 0u;
            for (unsigned i = 0u; i < M; ++i) cap_lead += recomp_netplay_sync_slew(&sub, 100000, caps[c]);
            capped = capped && cap_lead == (uint64_t)RECOMP_ROLLBACK_WINDOW * caps[c];
        }
        check("extreme advantage caps at the window", capped);
        // UINT64_MAX interval saturates without wrap or divide-by-zero.
        memset(&sub, 0, sizeof sub);
        sub.peer_count = M;
        uint64_t max_lead = 0u;
        for (unsigned i = 0u; i < M; ++i) max_lead += recomp_netplay_sync_slew(&sub, 100000, UINT64_MAX);
        check("UINT64_MAX interval saturates cleanly", max_lead == UINT64_MAX && sub.cooldown == M + 16u);
        memset(&sub, 0, sizeof sub);
        sub.peer_count = M;
        check("zero interval never syncs", recomp_netplay_sync_slew(&sub, 1, 0u) == 0u);
    }
    // Micro slew: half a frame banks, then drains in 1/16-frame steps and no more.
    {
        uint64_t micro = 0u, micro_total = 0u, first = 0u;
        const uint64_t half = interval_ns / 2u;
        for (unsigned i = 0u; i < 8u; ++i) {
            const uint64_t step = recomp_netplay_micro_slew_step(&micro, i == 0u ? half : 0u, interval_ns);
            if (i == 0u) first = step;
            micro_total += step;
        }
        check("half a frame drains in 1/16-frame steps", first == (interval_ns + 15u) / 16u &&
            micro_total == half && micro == 0u);
        check("micro slew: no interval, nothing banked", recomp_netplay_micro_slew_step(&micro, 5u, 0u) == 0u &&
            micro == 0u);
        check("micro slew step never zero", recomp_netplay_micro_slew_step(&micro, 1u, 1u) == 1u && micro == 0u);
        micro = UINT64_MAX - 2u;
        const uint64_t max_chunk = UINT64_MAX / RECOMP_NETPLAY_MICRO_SLEW_DIV +
            (UINT64_MAX % RECOMP_NETPLAY_MICRO_SLEW_DIV != 0u);
        check("micro slew saturates at UINT64_MAX",
            recomp_netplay_micro_slew_step(&micro, 10u, UINT64_MAX) == max_chunk &&
            micro == UINT64_MAX - max_chunk);
    }

    // A peer frame is sampled once, however many packets repeat it.
    recomp_rollback_init(&a, 0u);
    memset(&net_a, 0, sizeof net_a);
    a.frame = 3u;
    size = recomp_netplay_encode(&net_a, &a, 6, packet);
    memset(&net_b, 0, sizeof net_b);
    recomp_rollback_init(&b, 0u);
    for (int i = 0; i < 5; ++i) recomp_netplay_decode(&net_b, &b, packet, size);
    check("one sample per peer frame", net_b.peer_count == 1u && net_b.peer_samples[0] == 6);

    // Round trip jitter: the first ack sets the round trip with none, and a later one that differs adds some.
    {
        static RecompRollbackSession sender, receiver;
        static RecompNetplay snd, rx;
        recomp_rollback_init(&sender, 0u);
        recomp_rollback_init(&receiver, 0u);
        const RecompInputGamepad value = pad(5, 0);
        for (uint16_t i = 0u; i < 2u; ++i) recomp_rollback_add_local(&receiver, &value);
        // Contact at 0 so both pads count; pad 1 was sent 100 ms ago, pad 2 160 ms ago.
        const uint64_t jitter_now = netplay_now_ms();
        rx.peer_seen = true;
        rx.pads_stamped = 2u;
        rx.pad_sent_ms[0] = jitter_now - 100u;
        rx.pad_sent_ms[1] = jitter_now - 160u;
        recomp_rollback_add_remote(&sender, &value); /* the peer holds our pad 1: ack 1 */
        size_t size_one = recomp_netplay_encode(&snd, &sender, 0, packet);
        check("first ack sets the round trip with no jitter", recomp_netplay_decode(&rx, &receiver, packet, size_one) &&
            rx.rtt_known && rx.rtt_jitter_ms == 0u);
        recomp_rollback_add_remote(&sender, &value); /* and pad 2: ack 2 */
        size_one = recomp_netplay_encode(&snd, &sender, 0, packet);
        check("a differing ack moves the jitter", recomp_netplay_decode(&rx, &receiver, packet, size_one) &&
            rx.rtt_jitter_ms > 0u);
    }

    // Real sockets on loopback: pads cross both ways.
    recomp_rollback_init(&a, 0u);
    recomp_rollback_init(&b, 0u);
    check("open a", recomp_netplay_open(&net_a, 47801u, "127.0.0.1", 47802u));
    check("open b", recomp_netplay_open(&net_b, 47802u, "127.0.0.1", 47801u));
    const RecompInputGamepad seven = pad(7u, 0), nine = pad(9u, 0);
    recomp_rollback_add_local(&a, &seven);
    recomp_rollback_add_local(&b, &nine);
    for (unsigned tries = 0u; tries < 200u && (a.remote_count == 0u || b.remote_count == 0u); ++tries) {
        recomp_netplay_send(&net_a, &a, 0);
        recomp_netplay_send(&net_b, &b, 0);
        sleep_ms(5u);
        recomp_netplay_receive(&net_a, &a);
        recomp_netplay_receive(&net_b, &b);
    }
    check("socket pads", a.remote_count == 1u && a.remote[0].buttons == 9u &&
        b.remote_count == 1u && b.remote[0].buttons == 7u);
    // Pads first sent before contact time the other side's start, not the round trip.
    check("no round trip before contact", !net_a.rtt_known && !net_b.rtt_known);
    recomp_rollback_add_local(&a, &seven);
    recomp_rollback_add_local(&b, &nine);
    for (int i = 0; i < 50 && !(net_a.rtt_known && net_b.rtt_known); ++i) {
        recomp_netplay_send(&net_a, &a, 0);
        recomp_netplay_send(&net_b, &b, 0);
        sleep_ms(5u);
        recomp_netplay_receive(&net_a, &a);
        recomp_netplay_receive(&net_b, &b);
    }
    check("round trip", net_a.rtt_known && net_b.rtt_known && net_a.rtt_ms < 1000u && net_b.rtt_ms < 1000u);
    check("no goodbye yet", !net_a.peer_left && !net_b.peer_left);
    recomp_netplay_send_goodbye(&net_b);
    for (int i = 0; i < 50 && !net_a.peer_left; ++i) {
        sleep_ms(5u);
        recomp_netplay_receive(&net_a, &a);
    }
    check("goodbye arrives", net_a.peer_left && a.remote_count == 2u);
    recomp_netplay_close(&net_a);
    recomp_netplay_close(&net_b);

    static const char *const allowed[] = {"PLAYER1", "Ayane", "Raccoon", "Tycoon", "Spice", "Nigeria",
        "Homer", "Pakistan", "Hayabusa 2", "Nazir", "Maryann", "Fascia", "Heilman", "Kasumi1988",
        "Shelby88", ""};
    for (size_t i = 0u; i < sizeof allowed / sizeof *allowed; ++i)
        check(allowed[i], !recomp_netplay_name_banned(allowed[i]));
    static const char *const banned[] = {"N1GG3R", "xX_n i g g a_Xx", "f4g", "FAGS", "FAG123", "Tr4nny",
        "c00n", "Dyke_99", "niiiggggerrr", "\xc3\xa9" "faggot", "\xce\x9d\xce\x91\xce\x96\xce\x99", "1488",
        "14_88", "Kasumi14 88", "H1TL3R",
        "Sieg Heil", "N4ZI", "Nazis", "xXneonaziXx", "Fascist", "facist", "WhitePower", "kkk_lord",
        "Aryan", "HH88"};
    for (size_t i = 0u; i < sizeof banned / sizeof *banned; ++i)
        check(banned[i], recomp_netplay_name_banned(banned[i]));
    char longName[300];
    memset(longName, 'a', sizeof longName - 1u);
    longName[sizeof longName - 1u] = 0;
    check("too long to check", recomp_netplay_name_banned(longName));

    static const uint32_t rtts[] = {0u, 20u, 21u, 33u, 34u, 66u, 100u, 264u, 1000u, 0xffffffffu};
    static const uint32_t delays[] = {0u, 0u, 0u, 0u, 1u, 1u, 2u, 4u, 4u, 4u};
    for (size_t i = 0u; i < sizeof rtts / sizeof *rtts; ++i)
        check("suggested delay", recomp_netplay_suggested_delay(rtts[i]) == delays[i]);
    // The jitter- and budget-aware delay: zero jitter and two hidden frames give the room's suggestion.
    bool same_default = true;
    for (uint32_t rtt = 0u; rtt < 1200u; ++rtt)
        same_default = same_default && recomp_netplay_input_delay_for(rtt, 0u, 2u) == recomp_netplay_suggested_delay(rtt);
    check("delay for matches the suggestion", same_default);
    check("jitter raises the delay", recomp_netplay_input_delay_for(20u, 15u, 2u) == 1u &&
        recomp_netplay_input_delay_for(20u, 0u, 2u) == 0u);
    check("hidden budget scales the delay", recomp_netplay_input_delay_for(50u, 0u, 1u) == 2u &&
        recomp_netplay_input_delay_for(50u, 0u, 2u) == 1u && recomp_netplay_input_delay_for(50u, 0u, 3u) == 0u &&
        recomp_netplay_input_delay_for(50u, 0u, 0u) == 3u);
    check("delay for saturates without overflow", recomp_netplay_input_delay_for(UINT32_MAX, UINT32_MAX, 2u) == 4u &&
        recomp_netplay_input_delay_for(900u, 100u, 2u) == 4u && recomp_netplay_input_delay_for(0u, 0u, UINT32_MAX) == 0u);

    if (failures != 0) return 1;
    puts("PASS netplay carries pads, acks, advantage and goodbyes over UDP and screens names");
    return 0;
}
