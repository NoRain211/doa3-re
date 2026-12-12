/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_JUKEBOX_TOAST_H
#define DOA3_RECOMP_JUKEBOX_TOAST_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The Jukebox's now-playing toast: "album - track" for a few seconds after a
   track starts, drawn by the presenter as the lowest-priority runtime overlay
   (overlay_text.h), so the quit prompt or the free camera's panel covers it.
   It changes no fight or menu state: the state here is host-only. jukebox.c
   shows it for its own preview starts and for an assigned track the game
   starts. Text is cut to 64 characters, and to the overlay's line, at a
   character boundary, ending in "...". The overlay's font has no characters
   outside printable ASCII. */

/* A track start, from the game thread or the thread reading bgm.afs. */
void recomp_jukebox_toast_show(const char *album, const char *track);
/* Off draws nothing and drops any toast showing. */
void recomp_jukebox_toast_set_enabled(bool on);
/* Online (netplay, replays, SyncTest) nothing shows: both games must look alike. */
void recomp_jukebox_toast_set_online(bool online);
/* A boot: no toast from a previous run. */
void recomp_jukebox_toast_reset(void);
/* The caption and its opacity (0-255) now; false when nothing shows. */
bool recomp_jukebox_toast_current(char *text, size_t size, unsigned *alpha);
/* Once a frame on the game thread: hands the overlay its text, or none. */
void recomp_jukebox_toast_publish(void);

#ifdef __cplusplus
}
#endif

#endif
