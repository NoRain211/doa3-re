/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_JUKEBOX_H
#define DOA3_RECOMP_JUKEBOX_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The Jukebox plays DOA3's music from its disc's bgm.afs and the albums
   tools/import_soundtrack.py imports from the player's other discs
   (<jukebox>/<album>/tracks.txt), and assigns any of them to the game's own
   music: each entry of bgm.afs, by index. The archive has no names, so the
   DOA3 album labels its entries "Track 1", "Track 2" and so on, which
   <jukebox>/doa3/names.txt renames. Assignments live in
   <jukebox>/assignments.txt. The archive is served with every entry in a slot
   big enough for any track (afs_slots.h), so an assignment is a new source
   for that slot from the track's next start.

   All calls but the archive's entry-start callback are on the game thread. */

/* Once, before afs_slots installs: reads the albums from jukebox_root (NULL:
   "jukebox") and returns the largest track, which every slot must hold. */
uint64_t recomp_jukebox_prepare(const char *disc_root, const char *jukebox_root);
/* Each boot, after afs_slots installs: applies the saved assignments.
   Online (netplay, replays, SyncTest, input logs) both games must read the
   disc's bytes: the slots are off and no preview plays. */
void recomp_jukebox_install(bool online);
/* A reboot of the game in this process (synctest_modules.c): the preview
   stops, the toast goes, and the slots stay off until the next install. */
void recomp_jukebox_reset(void);
void recomp_jukebox_shutdown(void);

/* A Jukebox page's rows: Album, Track, Play Mode, Music Slot, Slot Plays,
   Import Disc (jukebox_import.h). DOA3 has no page in its menus yet; these
   are the model one draws from. */
enum { RECOMP_JUKEBOX_ROWS = 6 };
void recomp_jukebox_page_opened(void);
void recomp_jukebox_page_closed(void);
const char *recomp_jukebox_label(unsigned row);
unsigned recomp_jukebox_choices(unsigned row);   /* left/right steps through these */
unsigned recomp_jukebox_choice(unsigned row);
void recomp_jukebox_choose(unsigned row, unsigned choice);
void recomp_jukebox_confirm(unsigned row);
/* UTF-8, to show beside the row's label; and the help line for a row. */
const char *recomp_jukebox_value(unsigned row);
const char *recomp_jukebox_help(unsigned row);

/* Once a frame: feeds the preview, takes up an import that ended, and
   publishes the now-playing toast. */
void recomp_jukebox_pump(void);

#ifdef __cplusplus
}
#endif

#endif
