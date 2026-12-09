/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Jukebox toast without a game, a renderer or a clock: the text it
   carries, how it fades, its On/Off row, online suppression, and what it
   hands the runtime overlay to draw. */
#include "jukebox_toast.c"

static unsigned failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "jukebox toast: %s\n", #c); ++failures; } } while (0)

/* True when every multi-byte sequence is complete and well formed. */
static bool valid_utf8(const char *text)
{
    for (const unsigned char *at = (const unsigned char *)text; *at != 0u;) {
        if (*at < 0x80u) { ++at; continue; }
        const unsigned count = *at >= 0xc2u && *at <= 0xdfu ? 2u : *at >= 0xe0u && *at <= 0xefu ? 3u
            : *at >= 0xf0u && *at <= 0xf4u ? 4u : 0u;
        if (count == 0u) return false;
        for (unsigned i = 1u; i < count; ++i)
            if ((at[i] & 0xc0u) != 0x80u) return false;
        /* No overlong forms, surrogates or code points past U+10FFFF. */
        if ((*at == 0xe0u && at[1] < 0xa0u) || (*at == 0xedu && at[1] > 0x9fu) ||
            (*at == 0xf0u && at[1] < 0x90u) || (*at == 0xf4u && at[1] > 0x8fu)) return false;
        at += count;
    }
    return true;
}

static bool shown(const char *want, unsigned want_alpha, double now)
{
    char text[256];
    unsigned alpha = 0u;
    const bool visible = current_at(text, sizeof text, &alpha, now);
    if (!visible) {
        fprintf(stderr, "jukebox toast: nothing at %.0f ms\n", now);
        return false;
    }
    const bool ok = strcmp(text, want) == 0 && alpha == want_alpha;
    if (!ok) fprintf(stderr, "jukebox toast: at %.0f ms got '%s' %u, wanted '%s' %u\n", now, text, alpha, want, want_alpha);
    return ok;
}

int main(void)
{
    char text[256];
    unsigned alpha = 0u;

    /* Nothing playing, nothing shown. */
    recomp_jukebox_toast_reset();
    CHECK(!current_at(text, sizeof text, &alpha, 1000.0));

    /* A track start names the album and the track, fully opaque, then it
       holds and fades away. */
    show_at("DOA3", "Track One", 1000.0);
    CHECK(shown("DOA3 - Track One", 255u, 1000.0));
    CHECK(shown("DOA3 - Track One", 255u, 4199.0));
    CHECK(shown("DOA3 - Track One", 234u, 4300.0));
    CHECK(shown("DOA3 - Track One", 213u, 4398.0));
    CHECK(!current_at(text, sizeof text, &alpha, 5400.0));
    CHECK(!current_at(text, sizeof text, &alpha, 20000.0));

    /* A clock that went backwards hides it instead of showing it forever. */
    CHECK(!current_at(text, sizeof text, &alpha, 999.0));

    /* Off shows nothing, even for a track starting after the row changed. */
    recomp_jukebox_toast_set_enabled(false);
    show_at("DOA3", "Hidden", 20000.0);
    CHECK(!current_at(text, sizeof text, &alpha, 20000.0));
    recomp_jukebox_toast_set_enabled(true);
    show_at("DOA3", "Again", 20000.0);
    CHECK(shown("DOA3 - Again", 255u, 20000.0));

    /* A name with no track still names the album; a long one is cut to fit. */
    show_at("DOA4", "", 30000.0);
    CHECK(shown("DOA4", 255u, 30000.0));
    static char long_track[400];
    memset(long_track, 'A', sizeof long_track - 1u);
    show_at("DOA4", long_track, 40000.0);
    CHECK(current_at(text, sizeof text, &alpha, 40000.0) && strlen(text) <= MAX_CHARS &&
        strstr(text, "...") != NULL);

    /* Cutting a multi-byte name keeps whole characters, in the presenters'
       own buffer even when every character takes four bytes. */
    static const char *const wide[] = {"\xe6\x97\xa5", "\xf0\x9f\x8e\xb5"};
    for (unsigned w = 0u; w < 2u; ++w) {
        char wide_track[600], presenter[CAPTION_SIZE];
        wide_track[0] = '\0';
        for (unsigned i = 0u; i < 90u; ++i) strcat(wide_track, wide[w]);
        show_at("\xf0\x9f\x8e\xb5\xf0\x9f\x8e\xb5", wide_track, 50000.0);
        CHECK(current_at(presenter, sizeof presenter, &alpha, 50000.0) && valid_utf8(presenter) &&
            strlen(presenter) > 3u && strcmp(presenter + strlen(presenter) - 3u, "...") == 0);
    }

    /* A boot drops the last run's toast but keeps the setting. */
    recomp_jukebox_toast_reset();
    CHECK(!current_at(text, sizeof text, &alpha, 50000.0));
    show_at("DOA2U", "Kept", 60000.0);
    CHECK(shown("DOA2U - Kept", 255u, 60000.0));

    /* Published: the lowest-priority overlay, a title and the caption. */
    RecompOverlayText overlay;
    recomp_jukebox_toast_reset();
    recomp_jukebox_toast_publish();
    recomp_overlay_take(&overlay);
    CHECK(recomp_overlay_empty(&overlay));
    recomp_jukebox_toast_show("DOA3", "Track One");
    recomp_jukebox_toast_publish();
    recomp_overlay_take(&overlay);
    CHECK(strcmp(overlay.title, "Now Playing") == 0 && overlay.count == 1u &&
        strcmp(overlay.line[0], "DOA3 - Track One") == 0);
    /* The quit prompt and the free camera's panel cover it. */
    RecompOverlayText panel;
    recomp_overlay_clear(&panel);
    recomp_overlay_set_title(&panel, "Free camera");
    recomp_overlay_publish(RECOMP_OVERLAY_FREE_CAMERA, &panel);
    recomp_overlay_take(&overlay);
    CHECK(strcmp(overlay.title, "Free camera") == 0);
    recomp_overlay_clear(&panel);
    recomp_overlay_publish(RECOMP_OVERLAY_FREE_CAMERA, &panel);

    /* A caption longer than the overlay's line is cut to it at a character boundary. */
    char wide_track[600];
    wide_track[0] = '\0';
    for (unsigned i = 0u; i < 60u; ++i) strcat(wide_track, "\xe6\x97\xa5");
    recomp_jukebox_toast_show("DOA3", wide_track);
    recomp_jukebox_toast_publish();
    recomp_overlay_take(&overlay);
    const size_t length = strlen(overlay.line[0]);
    CHECK(length < RECOMP_OVERLAY_LINE_SIZE && valid_utf8(overlay.line[0]) &&
        strcmp(overlay.line[0] + length - 3u, "...") == 0);

    /* Online nothing shows, and a track named before is dropped. */
    recomp_jukebox_toast_set_online(true);
    recomp_jukebox_toast_publish();
    recomp_overlay_take(&overlay);
    CHECK(recomp_overlay_empty(&overlay));
    recomp_jukebox_toast_show("DOA3", "Online");
    CHECK(!recomp_jukebox_toast_current(text, sizeof text, &alpha));
    recomp_jukebox_toast_set_online(false);
    CHECK(!recomp_jukebox_toast_current(text, sizeof text, &alpha));
    recomp_jukebox_toast_show("DOA3", "Offline");
    CHECK(recomp_jukebox_toast_current(text, sizeof text, &alpha) && strcmp(text, "DOA3 - Offline") == 0);

    return failures == 0u ? 0 : 1;
}
