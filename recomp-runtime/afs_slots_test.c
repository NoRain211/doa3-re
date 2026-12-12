/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A synthetic nameless AFS written at run time: the overlay's layout, its
   rewritten table, assignments taking effect at a track's start, online
   (disabled) reads, the entry-start callback, and the D:/Z: open guard. */
#include "afs_slots.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "afs_slots:%d: %s\n", __LINE__, #c); ++failures; } } while (0)

enum { SECTOR = 2048, SLOT = 8192 }; /* the 7000-byte reservation, in sectors */
static const char *const ARCHIVE = "afs-slots-test.afs";
static const char *const TRACK = "afs-slots-test-track.bin";
static const char *const HUGE_TRACK = "afs-slots-test-huge.bin";
/* Entry sizes: 3000 and 5000 bytes, an empty entry, then 100 bytes. */
static const uint32_t SIZES[4] = {3000u, 5000u, 0u, 100u};
static const uint8_t FILL[4] = {'a', 'b', 0u, 'd'};

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void write_file(const char *path, const uint8_t *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    if (file == NULL) return;
    CHECK(fwrite(data, 1u, size, file) == size);
    fclose(file);
}

/* Entries back to back from 2048, each padded to a sector. Returns the size. */
static size_t make_archive(const char *path, bool named)
{
    static uint8_t afs[8 * SECTOR];
    memset(afs, 0, sizeof afs);
    memcpy(afs, "AFS\0", 4u);
    put32(afs + 4, 4u);
    uint32_t at = SECTOR;
    for (unsigned i = 0u; i < 4u; ++i) {
        put32(afs + 8u + 8u * i, SIZES[i] != 0u ? at : 0u);
        put32(afs + 12u + 8u * i, SIZES[i]);
        memset(afs + at, FILL[i], SIZES[i]);
        at += (SIZES[i] + SECTOR - 1u) / SECTOR * SECTOR;
    }
    if (named) { put32(afs + 8u + 8u * 4u, at); put32(afs + 12u + 8u * 4u, 48u * 4u); at += SECTOR; }
    write_file(path, afs, at);
    return at;
}

static uint8_t probe(uint64_t at)
{
    uint8_t byte = 0xeeu;
    uint32_t got = 0u;
    if (!recomp_afs_slots_read(at, &byte, 1u, &got) || got != 1u) return 0xeeu;
    return byte;
}

static unsigned starts, started[16];
static void on_start(unsigned index)
{
    if (starts < 16u) started[starts] = index;
    ++starts;
}

static void test_layout(size_t archive_size)
{
    CHECK(recomp_afs_slots_count() == 4u);
    CHECK(recomp_afs_slots_archive_size() == archive_size);
    /* The largest entry is 5000 bytes, the reservation 6000: slots of 6144. */
    CHECK(recomp_afs_slots_slot_size() == SLOT);
    CHECK(recomp_afs_slots_size() == SECTOR + 4u * SLOT);
    uint64_t offset = 0u, size = 0u;
    CHECK(recomp_afs_slots_entry(1u, &offset, &size) && offset == 3u * SECTOR && size == 5000u);
    CHECK(!recomp_afs_slots_entry(4u, &offset, &size));

    uint8_t table[8 + 8 * 5];
    uint32_t got = 0u;
    CHECK(recomp_afs_slots_read(0u, table, sizeof table, &got) && got == sizeof table);
    CHECK(memcmp(table, "AFS\0", 4u) == 0 && get32(table + 4) == 4u);
    for (unsigned i = 0u; i < 4u; ++i) {
        if (SIZES[i] == 0u) {
            CHECK(get32(table + 8u + 8u * i) == 0u && get32(table + 12u + 8u * i) == 0u);
            continue;
        }
        CHECK(get32(table + 8u + 8u * i) == SECTOR + SLOT * i);
        CHECK(get32(table + 12u + 8u * i) == SLOT);
    }
    CHECK(get32(table + 40) == 0u && get32(table + 44) == 0u);
    /* Each slot holds its own entry, then zeros to the slot's end. */
    CHECK(probe(SECTOR) == 'a' && probe(SECTOR + 2999u) == 'a' && probe(SECTOR + 3000u) == 0u);
    CHECK(probe(SECTOR + SLOT) == 'b' && probe(SECTOR + SLOT + 4999u) == 'b' && probe(SECTOR + SLOT + 5000u) == 0u);
    CHECK(probe(SECTOR + 3u * SLOT + 99u) == 'd' && probe(SECTOR + 4u * SLOT - 1u) == 0u);
    /* A read across a slot boundary, and one past the end that reads short. */
    uint8_t across[4];
    CHECK(recomp_afs_slots_read(SECTOR + SLOT - 2u, across, 4u, &got) && got == 4u);
    CHECK(across[0] == 0u && across[1] == 0u && across[2] == 'b' && across[3] == 'b');
    CHECK(recomp_afs_slots_read(SECTOR + 4u * SLOT - 2u, across, 4u, &got) && got == 2u);
    CHECK(recomp_afs_slots_read(SECTOR + 4u * SLOT, across, 4u, &got) && got == 0u);
}

static void test_assign(void)
{
    static uint8_t track[4000], huge[9000];
    memset(track, 'Q', sizeof track);
    memset(huge, 'Z', sizeof huge);
    write_file(TRACK, track, sizeof track);
    write_file(HUGE_TRACK, huge, sizeof huge);
    const uint64_t slot0 = SECTOR, slot1 = SECTOR + SLOT;

    recomp_afs_slots_set_entry_start_cb(on_start);
    starts = 0u;
    /* Mid-track the slot keeps playing what started; the next start plays the assignment. */
    CHECK(probe(slot0) == 'a' && starts == 1u && started[0] == 0u);
    CHECK(recomp_afs_slots_assign(0u, TRACK, 0u, 0u));
    CHECK(probe(slot0 + 10u) == 'a');
    CHECK(probe(slot0) == 'Q' && probe(slot0 + 3999u) == 'Q' && probe(slot0 + 4000u) == 0u);
    /* The same entry again is no new start; another entry, then this one, are. */
    CHECK(starts == 1u);
    CHECK(probe(slot1) == 'b' && starts == 2u && started[1] == 1u);
    CHECK(probe(slot0) == 'Q' && starts == 3u && started[2] == 0u);
    /* Part of a file: an entry of another archive, say. */
    CHECK(recomp_afs_slots_assign(1u, ARCHIVE, SECTOR, 3000u));
    CHECK(probe(slot1) == 'a' && probe(slot1 + 2999u) == 'a' && probe(slot1 + 3000u) == 0u);

    /* Too big, missing, empty or out of range: refused, the working track kept. */
    CHECK(!recomp_afs_slots_assign(0u, HUGE_TRACK, 0u, 0u));
    CHECK(!recomp_afs_slots_assign(0u, "afs-slots-test-missing.bin", 0u, 0u));
    CHECK(!recomp_afs_slots_assign(2u, TRACK, 0u, 0u));
    CHECK(!recomp_afs_slots_assign(4u, TRACK, 0u, 0u));
    CHECK(probe(slot0) == 'Q');

    /* Off (online): every slot plays its own entry and starts call nobody. */
    recomp_afs_slots_enable(false);
    const unsigned before = starts;
    CHECK(probe(slot0) == 'a' && probe(slot1) == 'b' && starts == before);
    /* Back on, the assignment plays from its next start. */
    recomp_afs_slots_enable(true);
    CHECK(probe(slot0) == 'Q' && starts == before + 1u);
    /* NULL puts the entry's own track back. */
    CHECK(recomp_afs_slots_assign(0u, NULL, 0u, 0u));
    CHECK(probe(slot0) == 'a');
    recomp_afs_slots_set_entry_start_cb(NULL);
    remove(TRACK);
    remove(HUGE_TRACK);
}

/* The D: to Z: cache copy must never see the overlay. */
static void test_guard(uint64_t size)
{
    const char *const z_copy = "C:\\Games\\DOA3\\.recomp-storage\\partition5\\bgm.afs";
    const char *const z_posix = "/srv/games/doa3/.recomp-storage/partition5/BGM.AFS";
    const char *const d_copy = "C:\\Games\\DOA3\\bgm.afs";
    CHECK(recomp_afs_slots_is_archive(z_copy) && recomp_afs_slots_is_archive(d_copy));
    CHECK(!recomp_afs_slots_is_archive("C:\\Games\\DOA3\\voice.afs"));
    CHECK(!recomp_afs_slots_is_archive("C:\\Games\\DOA3\\xbgm.afs"));
    /* Only the Z: copy, read-only, at the pristine size. */
    CHECK(recomp_afs_slots_attach(z_copy, size));
    CHECK(recomp_afs_slots_attach(z_posix, size));
    CHECK(!recomp_afs_slots_attach(d_copy, size));
    CHECK(!recomp_afs_slots_attach(z_copy, size - 1u));
    CHECK(!recomp_afs_slots_attach("C:\\Games\\DOA3\\.recomp-storage\\partition5\\sub\\bgm.afs", size));
    CHECK(!recomp_afs_slots_attach("C:\\Games\\DOA3\\.recomp-storage\\partition1\\bgm.afs", size));
    /* GENERIC_READ alone reads; GENERIC_WRITE, FILE_WRITE_DATA and DELETE write. */
    CHECK(!recomp_afs_slots_open_writes(0x80000000u | 0x00100000u));
    CHECK(recomp_afs_slots_open_writes(0x40000000u));
    CHECK(recomp_afs_slots_open_writes(0x00000002u));
    CHECK(recomp_afs_slots_open_writes(0x00010000u));
    /* While a copy may be writing, no new open is overlaid, Z: included. */
    recomp_afs_slots_writer(true);
    CHECK(!recomp_afs_slots_attach(z_copy, size));
    recomp_afs_slots_writer(true);
    recomp_afs_slots_writer(false);
    CHECK(!recomp_afs_slots_attach(z_copy, size));
    recomp_afs_slots_writer(false);
    CHECK(recomp_afs_slots_attach(z_copy, size));
    recomp_afs_slots_writer(false); /* an unmatched close does not go below zero */
    CHECK(recomp_afs_slots_attach(z_copy, size));
    /* Online, nothing is overlaid. */
    recomp_afs_slots_enable(false);
    CHECK(!recomp_afs_slots_attach(z_copy, size));
    recomp_afs_slots_enable(true);
}

int main(void)
{
    uint32_t got = 0u;
    uint8_t byte;
    /* Before install nothing is served. */
    CHECK(recomp_afs_slots_count() == 0u && !recomp_afs_slots_read(0u, &byte, 1u, &got));
    CHECK(!recomp_afs_slots_attach("x/.recomp-storage/partition5/bgm.afs", 0u));

    /* An archive with a name table is not one the overlay can rewrite. */
    make_archive(ARCHIVE, true);
    CHECK(!recomp_afs_slots_install(ARCHIVE));
    CHECK(recomp_afs_slots_count() == 0u);
    write_file(ARCHIVE, (const uint8_t *)"NOTANAFS", 8u);
    CHECK(!recomp_afs_slots_install(ARCHIVE));
    CHECK(!recomp_afs_slots_install("afs-slots-test-missing.afs"));

    const size_t size = make_archive(ARCHIVE, false);
    recomp_afs_slots_reserve(7000u);
    recomp_afs_slots_reserve(10u); /* the largest reservation wins */
    CHECK(recomp_afs_slots_install(ARCHIVE));
    test_layout(size);
    test_assign();
    test_guard(size);

    recomp_afs_slots_shutdown();
    CHECK(recomp_afs_slots_count() == 0u && !recomp_afs_slots_read(0u, &byte, 1u, &got));
    /* Without a reservation the slots fit the largest entry. */
    CHECK(recomp_afs_slots_install(ARCHIVE) && recomp_afs_slots_slot_size() == 3u * SECTOR);
    recomp_afs_slots_shutdown();
    remove(ARCHIVE);
    if (failures == 0u) printf("afs_slots: ok\n");
    return failures != 0u;
}
