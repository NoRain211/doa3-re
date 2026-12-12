/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "jukebox_toast.h"
#include "host_time.h"
#include "overlay_text.h"
#include "utf8_text.h"

#include <stdio.h>
#include <string.h>

/* Shown after a preview starts (the page's A, Play All and Shuffle advancing)
   and after the game starts a track assigned to one of its music entries,
   afs_slots' entry-start callback (afs_slots.h). The name comes from the
   Jukebox's own album and track text. Times are host milliseconds: the toast
   never reads the guest clock. */
enum {
    ALBUM_SIZE = 96, TRACK_SIZE = 288, /* room for the Jukebox's names, in UTF-8 */
    HOLD_MS = 3200,                    /* fully opaque this long... */
    FADE_MS = 1200,                    /* ...then this long fading out */
    MAX_CHARS = 64,                    /* a caption, not a paragraph */
    LINE_SIZE = ALBUM_SIZE + TRACK_SIZE + 4,
    CAPTION_SIZE = MAX_CHARS * 4 + 1, /* 64 characters of up to four UTF-8 bytes */
};

static char album_text[ALBUM_SIZE], track_text[TRACK_SIZE];
static double start_ms;
static bool showing, enabled = true, online;

#ifdef _WIN32
static SRWLOCK toast_lock = SRWLOCK_INIT;
static void lock(void) { AcquireSRWLockExclusive(&toast_lock); }
static void unlock(void) { ReleaseSRWLockExclusive(&toast_lock); }
#else
#include <pthread.h>
static pthread_mutex_t toast_lock = PTHREAD_MUTEX_INITIALIZER;
static void lock(void) { pthread_mutex_lock(&toast_lock); }
static void unlock(void) { pthread_mutex_unlock(&toast_lock); }
#endif

/* Monotonic host milliseconds: a clock change must not keep a toast up. */
static double now_ms(void) { return recomp_host_monotonic_ms(); }

/* 1 while it shows, falling to 0 at the end of the fade; -1 once it is gone.
   A clock that went backwards hides it rather than showing it forever. */
static double alpha_at(double now, double start)
{
    const double elapsed = now - start;
    if (elapsed < 0.0 || elapsed >= (double)(HOLD_MS + FADE_MS)) return -1.0;
    if (elapsed <= (double)HOLD_MS) return 1.0;
    return 1.0 - (elapsed - (double)HOLD_MS) / (double)FADE_MS;
}

/* Copies whole characters only: a cut never splits one. */
static void copy_utf8(char *out, size_t size, const char *text)
{
    size_t used = 0u;
    while (*text != '\0') {
        const char *next = text;
        recomp_utf8_next(&next);
        const size_t bytes = (size_t)(next - text);
        if (used + bytes + 1u > size) break;
        memcpy(out + used, text, bytes);
        used += bytes;
        text = next;
    }
    out[used] = '\0';
}

static void show_at(const char *album, const char *track, double now)
{
    char next_album[ALBUM_SIZE], next_track[TRACK_SIZE];
    memset(next_album, 0, sizeof next_album);
    memset(next_track, 0, sizeof next_track);
    copy_utf8(next_album, sizeof next_album, album != NULL ? album : "");
    copy_utf8(next_track, sizeof next_track, track != NULL ? track : "");
    lock();
    if (enabled && !online) {
        memcpy(album_text, next_album, sizeof album_text);
        memcpy(track_text, next_track, sizeof track_text);
        start_ms = now;
        showing = true;
    }
    unlock();
}

void recomp_jukebox_toast_show(const char *album, const char *track)
{
    show_at(album, track, now_ms());
}

void recomp_jukebox_toast_set_enabled(bool on)
{
    lock();
    enabled = on;
    if (!on) showing = false;
    unlock();
}

void recomp_jukebox_toast_reset(void)
{
    lock();
    memset(album_text, 0, sizeof album_text);
    memset(track_text, 0, sizeof track_text);
    start_ms = 0.0;
    showing = false;
    unlock();
}

/* Cuts to the first keep characters and marks the cut. */
static void cut_to(char *out, size_t size, const char *text, unsigned keep)
{
    if (size < 4u) { /* no room for the "..." mark */
        if (size != 0u) out[0] = '\0';
        return;
    }
    const char *end = text;
    for (unsigned i = 0u; i < keep && *end != '\0'; ++i) recomp_utf8_next(&end);
    size_t bytes = (size_t)(end - text);
    if (bytes + 4u > size) bytes = size - 4u;
    memcpy(out, text, bytes);
    memcpy(out + bytes, "...", 4u);
}
/* Counts characters, one per UTF-8 code point. */
static unsigned text_chars(const char *text)
{
    unsigned count = 0u;
    for (const char *at = text; *at != '\0'; ++count) recomp_utf8_next(&at);
    return count;
}

/* Cuts to max_chars code points and marks the cut, without splitting one. */
static void fit_text(char *out, size_t size, const char *text, unsigned max_chars)
{
    if (text_chars(text) <= max_chars) snprintf(out, size, "%s", text);
    else cut_to(out, size, text, max_chars > 3u ? max_chars - 3u : 0u);
}

static bool current_at(char *text, size_t size, unsigned *alpha, double now)
{
    char album[ALBUM_SIZE], track[TRACK_SIZE], line[LINE_SIZE];
    double start;
    lock();
    const bool on = showing && enabled && !online;
    memcpy(album, album_text, sizeof album);
    memcpy(track, track_text, sizeof track);
    start = start_ms;
    unlock();
    if (!on) return false;
    const double cover = alpha_at(now, start);
    if (cover < 0.0) return false;
    if (album[0] != '\0' && track[0] != '\0') snprintf(line, sizeof line, "%s - %s", album, track);
    else snprintf(line, sizeof line, "%s", album[0] != '\0' ? album : track);
    if (text != NULL && size > 0u) fit_text(text, size, line, MAX_CHARS);
    if (alpha != NULL) *alpha = (unsigned)(cover * 255.0 + 0.5);
    return text != NULL && size > 0u && text[0] != '\0';
}

bool recomp_jukebox_toast_current(char *text, size_t size, unsigned *alpha)
{
    return current_at(text, size, alpha, now_ms());
}

void recomp_jukebox_toast_set_online(bool on)
{
    lock();
    online = on;
    showing = false; /* a track named before a session is not what plays after it */
    unlock();
}

/* The overlay's line holds fewer bytes than a caption may: cut again at a
   character boundary. */
static void fit_line(char *out, size_t size, const char *text)
{
    if (strlen(text) < size) { snprintf(out, size, "%s", text); return; }
    const char *end = text;
    while (*end != '\0') {
        const char *next = end;
        recomp_utf8_next(&next);
        if ((size_t)(next - text) + 4u > size) break;
        end = next;
    }
    const size_t bytes = (size_t)(end - text);
    memcpy(out, text, bytes);
    memcpy(out + bytes, "...", 4u);
}

/* shortcut: the overlay draws at full opacity, so the toast shows through its
   hold and fade and then goes; pass alpha to the presenters to fade it. */
void recomp_jukebox_toast_publish(void)
{
    char caption[CAPTION_SIZE], line[RECOMP_OVERLAY_LINE_SIZE];
    RecompOverlayText text;
    recomp_overlay_clear(&text);
    if (recomp_jukebox_toast_current(caption, sizeof caption, NULL)) {
        fit_line(line, sizeof line, caption);
        recomp_overlay_set_title(&text, "Now Playing");
        recomp_overlay_add_line(&text, "%s", line);
    }
    recomp_overlay_publish(RECOMP_OVERLAY_JUKEBOX_TOAST, &text);
}
