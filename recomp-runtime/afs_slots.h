/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOA3_RECOMP_AFS_SLOTS_H
#define DOA3_RECOMP_AFS_SLOTS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The Jukebox's slots in DOA3's music archive, bgm.afs. That archive has no
   name table: "AFS\0", an entry count, then an offset and a length per entry,
   each entry 2048-byte aligned. The game reads its table once, so the overlay
   serves the archive with every entry in a slot of one size, big enough for
   the largest track the Jukebox may assign, and the table rewritten to match.
   An assignment then only changes which bytes fill a slot. It takes effect at
   the next read of the slot's first byte (a track starting), so a playing
   track is never cut into another. Bytes past a track's end read as zeros,
   which the game never plays: an ADX ends at its end marker.

   Original entries are read from the archive install opened (the disc's
   copy), never through the guest's handle.

   D: to Z: cache safety. DOA3 copies bgm.afs from D: to its Z: utility drive
   (.recomp-storage/partition5) on first boot and then plays music from Z:.
   Its boot opens D:'s copy to list it, keeps that handle and later copies
   through it, and compares sizes. So:
   - only the Z: copy is overlaid; a D: handle always reads the disc's bytes,
     so a copy never takes the overlay's layout;
   - a handle opened with any write access is never overlaid;
   - while any handle may write a bgm.afs (a copy being written), no new
     handle is overlaid;
   - only a Z: copy the pristine archive's size is overlaid, and kernel_file.c
     still reports that size, so the game's cache check sees what it wrote.
   All functions are thread-safe. */

/* Before install: the room each slot must have. The largest call wins. */
void recomp_afs_slots_reserve(uint64_t slot_size);
/* Reads the archive's table; false (and nothing served) when it is not a
   nameless AFS or the overlay would pass 4 GB. */
bool recomp_afs_slots_install(const char *archive_path);
void recomp_afs_slots_shutdown(void);

/* Entries, 0 before install; the uniform slot; the archive's and the
   overlay's sizes. */
unsigned recomp_afs_slots_count(void);
uint64_t recomp_afs_slots_slot_size(void);
uint64_t recomp_afs_slots_archive_size(void);
uint64_t recomp_afs_slots_size(void);
/* An entry's place in the archive install read (not the overlay). */
bool recomp_afs_slots_entry(unsigned index, uint64_t *offset, uint64_t *size);

/* A slot's next track: size bytes of source_path from offset (size 0: to
   its end). NULL puts the entry's own track back. False when it does not
   fit the slot, cannot be read, or the entry is empty or out of range. */
bool recomp_afs_slots_assign(unsigned index, const char *source_path, uint64_t offset, uint64_t size);
/* Off (online): every slot plays its entry's own track and no new handle
   is overlaid, so both games read the disc's bytes. */
void recomp_afs_slots_enable(bool enabled);

/* Called, with no lock held, on the reading thread when a slot's first byte
   is read for an entry other than the last one started. Setting it (NULL
   too) forgets the last start. */
typedef void (*RecompAfsSlotsEntryStart)(unsigned index);
void recomp_afs_slots_set_entry_start_cb(RecompAfsSlotsEntryStart cb);

/* The overlay's bytes at offset; past its end reads short, as a file does.
   False on a host read error. */
bool recomp_afs_slots_read(uint64_t offset, void *buffer, uint32_t length, uint32_t *read);

/* ---- The guard kernel_file.c applies to each open --------------------- */

/* Whether host_path names a bgm.afs, on D: or Z:. */
bool recomp_afs_slots_is_archive(const char *host_path);
/* Whether these access rights may change the file. */
bool recomp_afs_slots_open_writes(uint32_t desired_access);
/* A handle that may write a bgm.afs opened (true) or closed (false). */
void recomp_afs_slots_writer(bool opened);
/* Whether a read-only open of host_path, host_size bytes long, is served
   through the overlay: installed and enabled, the Z: copy, the pristine
   size, and no writer open. */
bool recomp_afs_slots_attach(const char *host_path, uint64_t host_size);

#ifdef __cplusplus
}
#endif

#endif
