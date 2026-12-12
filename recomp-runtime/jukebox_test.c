/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
/* Exercise the player, the disc album, the names and assignments' files,
   and assignments through afs_slots, without a game or audio device. The
   archives below are synthetic and written at run time. */
#include "adx_encoder.h"
#include "jukebox.c"

static unsigned failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "jukebox:%d: %s\n", __LINE__, #c); ++failures; } } while (0)

/* The toast is the runner's overlay: record what the Jukebox asks it to show. */
static unsigned toasts;
static char toast_album[32], toast_track[96];
static bool toast_online;
void recomp_jukebox_toast_show(const char *album, const char *track)
{
    ++toasts;
    snprintf(toast_album, sizeof toast_album, "%s", album);
    snprintf(toast_track, sizeof toast_track, "%s", track);
}
void recomp_jukebox_toast_reset(void)
{
    toasts = 0u;
    toast_album[0] = toast_track[0] = '\0';
}
void recomp_jukebox_toast_set_online(bool online) { toast_online = online; }
void recomp_jukebox_toast_publish(void) {}

static unsigned resets;
static bool game_muted;
void recomp_audio_output_reset_voice(uint32_t slot) { (void)slot; ++resets; }
void recomp_dsound_set_output_muted(bool muted) { game_muted = muted; }
/* The importer, faked: the page only starts it and reads how it ended. */
static RecompJukeboxImport fake_import;
static char fake_line[160];
static bool fake_available = true, fake_busy;
static unsigned import_starts;
bool recomp_jukebox_import_available(void) { return fake_available; }
bool recomp_jukebox_import_start(const char *out)
{
    (void)out;
    if (fake_busy) return false;
    ++import_starts;
    return true;
}
RecompJukeboxImport recomp_jukebox_import_poll(char *line, size_t size)
{
    snprintf(line, size, "%s", fake_line);
    const RecompJukeboxImport state = fake_import;
    if (state == RECOMP_JUKEBOX_IMPORT_DONE || state == RECOMP_JUKEBOX_IMPORT_FAILED) fake_import = RECOMP_JUKEBOX_IMPORT_IDLE;
    return state;
}
static bool allow_submit;
static uint32_t last_submit_bytes;
void recomp_audio_output_submit(uint32_t slot, const uint8_t *pcm, uint32_t bytes,
    uint32_t rate, uint32_t channels, uint32_t bits, int32_t volume)
{
    (void)slot; (void)pcm; (void)rate; (void)channels; (void)bits; (void)volume;
    if (!allow_submit) abort(); /* Unexpected audio emission. */
    last_submit_bytes = bytes;
}

static void write_file(const char *path, const void *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    if (file == NULL) return;
    CHECK(fwrite(data, 1u, size, file) == size);
    fclose(file);
}

static size_t read_text(const char *path, char *out, size_t size)
{
    out[0] = '\0';
    FILE *file = fopen(path, "rb");
    if (file == NULL) return 0u;
    const size_t got = fread(out, 1u, size - 1u, file);
    fclose(file);
    out[got] = '\0';
    return got;
}

static unsigned count_text(const char *text, const char *part)
{
    unsigned count = 0u;
    for (const char *at = strstr(text, part); at != NULL; at = strstr(at + 1, part)) ++count;
    return count;
}

/* names.txt keeps the player's own lines and only adds the missing ones. */
static void test_names(const char *base)
{
    static const char initial[] =
        "# keep me\nalbum = Player Title\none.adx = Renamed\nmystery = whatever\n";
    char path[512], text[4096], again[4096];
    make_folder(base);
    snprintf(jukebox_root, sizeof jukebox_root, "%s/names", base);
    make_folder(jukebox_root);
    snprintf(path, sizeof path, "%s/album", jukebox_root);
    make_folder(path);
    snprintf(path, sizeof path, "%s/album/names.txt", jukebox_root);
    write_file(path, initial, sizeof initial - 1u);

    Track tracks[2] = {{0}};
    snprintf(tracks[0].file, sizeof tracks[0].file, "one.adx");
    snprintf(tracks[0].name, sizeof tracks[0].name, "One");
    snprintf(tracks[1].file, sizeof tracks[1].file, "two.adx");
    snprintf(tracks[1].name, sizeof tracks[1].name, "Two");
    Album album = {0};
    album.tracks = tracks;
    album.count = 2u;
    snprintf(album.tab, sizeof album.tab, "TEST");
    snprintf(album.title, sizeof album.title, "Default");
    apply_names(&album, "album");
    CHECK(strcmp(album.title, "Player Title") == 0);
    CHECK(strcmp(tracks[0].name, "Renamed") == 0 && strcmp(tracks[1].name, "Two") == 0);
    (void)read_text(path, text, sizeof text);
    CHECK(strstr(text, "# keep me") != NULL);
    CHECK(strstr(text, "mystery = whatever") != NULL);
    CHECK(strstr(text, "album = Player Title") != NULL);
    CHECK(count_text(text, "one.adx") == 1u);
    CHECK(strstr(text, "two.adx = Two") != NULL);
    /* Complete: a second pass leaves every line where it was. */
    apply_names(&album, "album");
    CHECK(read_text(path, again, sizeof again) == strlen(text) && strcmp(text, again) == 0);

    /* A line longer than PATH_SIZE stays one line: its tail that looks like an
       entry renames nothing, and the line is kept whole. */
    static char long_comment[1100];
    memset(long_comment, 'x', 1023u);
    long_comment[0] = '#';
    snprintf(long_comment + 1023, sizeof long_comment - 1023u, "two.adx = Sneaky\n");
    write_file(path, long_comment, strlen(long_comment));
    apply_names(&album, "album");
    CHECK(strcmp(tracks[1].name, "Two") == 0);
    CHECK(read_text(path, again, sizeof again) > 0u && strstr(again, long_comment) != NULL);

    /* Its last line without a newline is kept, and gains one. */
    write_file(path, "# last", 6u);
    apply_names(&album, "album");
    (void)read_text(path, again, sizeof again);
    CHECK(strcmp(again, "# last\nalbum = Player Title\n\none.adx = Renamed\ntwo.adx = Two\n") == 0);

    /* A file that exists but cannot be read is not intact: a directory fails to
       open on Windows and fails to read elsewhere. Only an absent one is. */
    Lines lines;
    snprintf(path, sizeof path, "%s/unreadable", jukebox_root);
    make_folder(path);
    lines_open(&lines, path);
    while (lines_next(&lines)) {}
    CHECK(!lines.intact);
    lines_close(&lines);
    snprintf(path, sizeof path, "%s/absent.txt", jukebox_root);
    lines_open(&lines, path);
    while (lines_next(&lines)) {}
    CHECK(lines.intact);
    lines_close(&lines);
}

/* tracks.txt may only name files beside it. */
static void test_tracks(const char *base)
{
    static const char tracks[] =
        "#title\tBad Album\n"
        "good.adx\t-2\t-2\tGood\n"
        "../evil.adx\t-2\t-2\tEvil\n"
        "sub/bad.adx\t-2\t-2\tSub\n"
        "c:abs.adx\t-2\t-2\tAbs\n"
        "\t-2\t-2\tEmpty\n"
        "back\\slash.adx\t-2\t-2\tBack\n";
    char path[512];
    make_folder(base);
    snprintf(jukebox_root, sizeof jukebox_root, "%s/folders", base);
    make_folder(jukebox_root);
    snprintf(path, sizeof path, "%s/bad", jukebox_root);
    make_folder(path);
    snprintf(path, sizeof path, "%s/bad/tracks.txt", jukebox_root);
    write_file(path, tracks, sizeof tracks - 1u);

    Album album = {0};
    album.missing = "none";
    load_folder(&album, "bad", "BAD");
    CHECK(strcmp(album.title, "Bad Album") == 0);
    CHECK(album.count == 1u);
    if (album.count == 1u) {
        CHECK(strcmp(album.tracks[0].name, "Good") == 0);
        CHECK(strcmp(album.tracks[0].file, "good.adx") == 0);
        snprintf(path, sizeof path, "%s/bad/good.adx", jukebox_root);
        CHECK(strcmp(album.tracks[0].path, path) == 0);
    }
    free(album.tracks);
}

#ifndef _WIN32
/* A known album's folder in other capitals is still that album, and is not
   listed twice. */
static void test_known_folder_case(const char *base)
{
    static const char tracks[] = "song.adx\t-2\t-2\tSong\n";
    char path[512];
    make_folder(base);
    snprintf(jukebox_root, sizeof jukebox_root, "%s/case", base);
    make_folder(jukebox_root);
    snprintf(disc_root, sizeof disc_root, "%s", base); /* no disc: the DOA3 album is empty */
    snprintf(path, sizeof path, "%s/doaxbv", jukebox_root); /* an empty exact name must not win */
    make_folder(path);
    snprintf(path, sizeof path, "%s/DOAXBV", jukebox_root);
    make_folder(path);
    snprintf(path, sizeof path, "%s/DOAXBV/song.adx", jukebox_root);
    write_file(path, "QQQQ", 4u);
    snprintf(path, sizeof path, "%s/DOAXBV/tracks.txt", jukebox_root);
    write_file(path, tracks, sizeof tracks - 1u);
    load_library();
    const int album = find_album("DOAX");
    CHECK(album >= 0 && albums[album].count == 1u);
    unsigned listed = 0u;
    for (unsigned a = 0u; a < album_count; ++a) listed += albums[a].count;
    CHECK(listed == 1u);
}
#endif

/* The player's files name music in any case. */
static void test_target_names(void)
{
    target_count = 2u;
    memset(targets, 0, sizeof targets);
    snprintf(targets[0].file, sizeof targets[0].file, "00");
    snprintf(targets[0].name, sizeof targets[0].name, "Kasumi");
    snprintf(targets[1].file, sizeof targets[1].file, "01");
    snprintf(targets[1].name, sizeof targets[1].name, "Leon");
    targets[1].entry = 1;
    CHECK(find_target("00") == 0);
    CHECK(find_target("01") == 1);
    CHECK(find_target("02") == -1);
    target_count = 0u;
}

/* Synthetic discs below write their own nameless bgm.afs; nothing here is retail data. */
enum { AFS_ENTRY = 0x800, AFS_ENTRY_SIZE = 0x800, RATE = 22050, SECONDS = 22050 };

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

/* The 0x20-byte ADX header of an entry: one channel, RATE, a given length. */
static void put_adx(uint8_t *entry, uint32_t samples)
{
    entry[0] = 0x80u; entry[1] = 0x00u; entry[2] = 0x20u;
    entry[4] = 3u; entry[5] = 0x12u; entry[6] = 4u; entry[7] = 1u;
    put_be32(entry + 8, RATE);
    put_be32(entry + 12, samples);
}

/* <disc>/bgm.afs with an entry per sample count: an ADX that long, or for 0
   filler bytes, as the disc's filler entry. Returns the archive's size. */
static size_t make_archive(const char *disc, const uint32_t samples[], unsigned count)
{
    static uint8_t afs[AFS_ENTRY + AFS_ENTRY_SIZE * 8u];
    char path[512];
    memset(afs, 0, sizeof afs);
    memcpy(afs, "AFS\0", 4u);
    put32(afs + 4, count);
    for (unsigned i = 0u; i < count; ++i) {
        put32(afs + 8u + 8u * i, AFS_ENTRY + AFS_ENTRY_SIZE * i);
        put32(afs + 12u + 8u * i, AFS_ENTRY_SIZE);
        memset(afs + AFS_ENTRY + AFS_ENTRY_SIZE * i, 'a', AFS_ENTRY_SIZE);
        if (samples[i] != 0u) put_adx(afs + AFS_ENTRY + AFS_ENTRY_SIZE * i, samples[i]);
    }
    make_folder(disc);
    snprintf(path, sizeof path, "%s/bgm.afs", disc);
    const size_t size = AFS_ENTRY + AFS_ENTRY_SIZE * count;
    write_file(path, afs, size);
    return size;
}

/* The disc album: each ADX entry by index, the filler skipped, renamed by names.txt. */
static void test_disc_album(const char *base)
{
    char disc[512], path[512], text[2048];
    make_folder(base);
    snprintf(disc, sizeof disc, "%s/disc", base);
    static const uint32_t samples[] = {SECONDS, 0u, SECONDS};
    make_archive(disc, samples, 3u);
    snprintf(jukebox_root, sizeof jukebox_root, "%s/jukebox", base);
    make_folder(jukebox_root);
    snprintf(path, sizeof path, "%s/doa3", jukebox_root);
    make_folder(path);
    snprintf(path, sizeof path, "%s/doa3/names.txt", jukebox_root);
    write_file(path, "02 = Stage Theme\n", 17u);
    recomp_jukebox_prepare(disc, jukebox_root);
    CHECK(album_count >= 1u && strcmp(albums[0].tab, "DOA3") == 0);
    CHECK(find_album("GAME") == 0);
    CHECK(albums[0].count == 2u);
    if (albums[0].count == 2u) {
        CHECK(strcmp(albums[0].tracks[0].file, "00") == 0 && strcmp(albums[0].tracks[0].name, "Kasumi") == 0);
        CHECK(albums[0].tracks[0].entry == 0 && albums[0].tracks[0].offset == AFS_ENTRY);
        CHECK(albums[0].tracks[0].size == AFS_ENTRY_SIZE);
        CHECK(strcmp(albums[0].tracks[1].file, "02") == 0 && strcmp(albums[0].tracks[1].name, "Stage Theme") == 0);
        CHECK(albums[0].tracks[1].entry == 2);
    }
    /* names.txt gains the tracks it lacks and keeps the player's line. */
    (void)read_text(path, text, sizeof text);
    CHECK(strstr(text, "02 = Stage Theme") != NULL && strstr(text, "00 = Kasumi") != NULL);
    CHECK(strstr(text, "01 =") == NULL);

    /* Without afs_slots installed nothing can be assigned, and nothing is. */
    recomp_jukebox_install(false);
    CHECK(!assigning && target_count == 0u);
    recomp_jukebox_shutdown();

    /* No disc archive: the album is empty and says why. */
    snprintf(disc, sizeof disc, "%s/no-disc", base);
    make_folder(disc);
    recomp_jukebox_prepare(disc, jukebox_root);
    CHECK(albums[0].count == 0u && strcmp(albums[0].missing, "Not on the disc") == 0);
    recomp_jukebox_shutdown();
}

static void test_known_albums(const char *base)
{
    static const char *const FOLDERS[] = {"doa2u", "doa4", "doaxbv", "doa2u-movies", "mine1", "mine2", "mine3"};
    static const char *const TABS[] = {"DOA2U", "DOA4", "DOAX", "DOA2U-MOVIES", "MINE1", "MINE2", "MINE3"};
    static const char tracks[] = "a.adx\t-2\t-2\tA\n";
    enum { FOLDER_COUNT = sizeof FOLDERS / sizeof FOLDERS[0] };
    char path[512];
    make_folder(base);
    snprintf(jukebox_root, sizeof jukebox_root, "%s/known", base);
    make_folder(jukebox_root);
    for (unsigned i = 0u; i < FOLDER_COUNT; ++i) {
        snprintf(path, sizeof path, "%s/%s", jukebox_root, FOLDERS[i]);
        make_folder(path);
        snprintf(path, sizeof path, "%s/%s/tracks.txt", jukebox_root, FOLDERS[i]);
        write_file(path, tracks, sizeof tracks - 1u);
    }
    snprintf(disc_root, sizeof disc_root, "%s", base); /* no disc: the DOA3 album is empty */
    load_library();
    CHECK(strcmp(albums[0].tab, "DOA3") == 0);
    for (unsigned i = 0u; i < FOLDER_COUNT; ++i) {
        const int album = find_album(TABS[i]);
        CHECK(album >= 0);
        if (album >= 0) {
            CHECK(strcmp(albums[album].tab, TABS[i]) == 0);
            CHECK(albums[album].count == 1u);
        }
    }
    for (unsigned a = 0u; a < album_count; ++a) free(albums[a].tracks);
    album_count = 0u;
}

/* What the entry plays when its track starts now. */
static uint8_t entry_byte(uint64_t at)
{
    uint8_t probe[8] = {0};
    uint32_t got = 0u;
    if (!recomp_afs_slots_read(at, probe, sizeof probe, &got) || got != sizeof probe) return 0u;
    return probe[0];
}

/* An entry's offset in the served table. */
static uint64_t served_offset(unsigned index)
{
    uint8_t pair[4] = {0};
    uint32_t got = 0u;
    if (!recomp_afs_slots_read(8u + 8u * index, pair, sizeof pair, &got) || got != sizeof pair) return 0u;
    return (uint64_t)pair[0] | (uint64_t)pair[1] << 8 | (uint64_t)pair[2] << 16 | (uint64_t)pair[3] << 24;
}

/* Assigning keeps a failed change from losing the track that worked, and a
   reload puts a target the file no longer names back on its own music. */
static void test_assignments(const char *base)
{
    static uint8_t huge_data[7000];
    static const char tracks[] = "track.adx\t-2\t-2\tTrack\nhuge.adx\t-2\t-2\tHuge\n";
    char disc[512], path[512], text[2048];
    memset(huge_data, 'Z', sizeof huge_data);
    make_folder(base);
    snprintf(disc, sizeof disc, "%s/disc", base);
    {
        /* Two tracks, then the filler entry. */
        static const uint32_t samples[] = {SECONDS, SECONDS, 0u};
        make_archive(disc, samples, 3u);
    }
    snprintf(jukebox_root, sizeof jukebox_root, "%s/jukebox", base);
    make_folder(jukebox_root);
    snprintf(path, sizeof path, "%s/assignments.txt", jukebox_root);
    remove(path);
    snprintf(path, sizeof path, "%s/doa3/names.txt", jukebox_root);
    remove(path); /* an earlier run's names would rename the disc's tracks */
    snprintf(path, sizeof path, "%s/doa4", jukebox_root);
    make_folder(path);
    snprintf(path, sizeof path, "%s/doa4/track.adx", jukebox_root);
    write_file(path, "QQQQQQ", 6u);
    snprintf(path, sizeof path, "%s/doa4/huge.adx", jukebox_root);
    write_file(path, huge_data, sizeof huge_data);
    snprintf(path, sizeof path, "%s/doa4/tracks.txt", jukebox_root);
    write_file(path, tracks, sizeof tracks - 1u);

    /* The runner reserves the largest track; this test reserves less, so huge does not fit. */
    CHECK(recomp_jukebox_prepare(disc, jukebox_root) == sizeof huge_data);
    recomp_afs_slots_reserve(5000u);
    snprintf(path, sizeof path, "%s/bgm.afs", disc);
    CHECK(recomp_afs_slots_install(path));
    recomp_jukebox_install(false);
    CHECK(assigning && !toast_online);
    CHECK(target_count == 2u);
    if (target_count == 2u) {
        CHECK(strcmp(targets[0].file, "00") == 0 && strcmp(targets[0].name, "Kasumi") == 0);
        CHECK(targets[0].entry == 0 && targets[1].entry == 1);
    }
    const uint64_t at = served_offset(0u), second_at = served_offset(1u);
    CHECK(at != 0u && second_at == at + recomp_afs_slots_slot_size());
    CHECK(entry_byte(at) == 0x80u);

    const int doa4 = find_album("DOA4");
    const int track = doa4 >= 0 ? find_track((unsigned)doa4, "track.adx") : -1;
    const int huge = doa4 >= 0 ? find_track((unsigned)doa4, "huge.adx") : -1;
    CHECK(track >= 0 && huge >= 0);
    if (doa4 >= 0 && track >= 0 && huge >= 0) {
        /* A track that fits plays from the slot. */
        page.album = (unsigned)doa4;
        page.track = (unsigned)track;
        page.target = 0u;
        recomp_jukebox_confirm(ROW_TARGET);
        CHECK(targets[0].album == doa4 && targets[0].track == track);
        CHECK(entry_byte(at) == 'Q');
        /* The assigned track's first read is a track start: the toast names it. */
        CHECK(toasts == 1u && strcmp(toast_album, "DOA4") == 0 && strcmp(toast_track, "Track") == 0);
        /* The same music reopened is no new track. */
        CHECK(entry_byte(at) == 'Q');
        CHECK(toasts == 1u);
        /* An entry with no assignment starts no toast, but it is other music:
           the assigned one starting after it is a change again. */
        CHECK(entry_byte(second_at) == 0x80u);
        CHECK(toasts == 1u);
        CHECK(entry_byte(at) == 'Q');
        CHECK(toasts == 2u);
        /* A track index past the album (a half-written assignment) names nothing. */
        const int kept = targets[0].track;
        targets[0].track = (int)albums[doa4].count;
        (void)entry_byte(second_at);
        (void)entry_byte(at);
        CHECK(toasts == 2u);
        targets[0].track = kept;
        /* A preview's own start is something else sounding: the game's next
           start of the assigned music names it again. */
        (void)entry_byte(second_at);
        (void)entry_byte(at);
        const unsigned before_preview = toasts;
        forget_start();
        CHECK(entry_byte(at) == 'Q' && toasts == before_preview + 1u);

        /* An online boot plays the disc's own music, with no toast, and the
           page plays nothing over the game. */
        recomp_jukebox_install(true);
        CHECK(!assigning && toast_online && entry_byte(at) == 0x80u && toasts == 0u);
        recomp_jukebox_confirm(ROW_TRACK);
        CHECK(!player.playing && strstr(page.note, "online") != NULL);
        /* The next offline boot applies the saved assignment again. */
        recomp_jukebox_install(false);
        CHECK(assigning && !toast_online && entry_byte(at) == 'Q' && toasts == 1u);
        snprintf(path, sizeof path, "%s/assignments.txt", jukebox_root);
        (void)read_text(path, text, sizeof text);
        CHECK(strstr(text, "00\tDOA4\ttrack.adx") != NULL);

        /* The page reload keeps an assignment that still resolves. */
        recomp_jukebox_page_opened();
        CHECK(targets[0].album == doa4 && targets[0].track == track);
        CHECK(entry_byte(at) == 'Q');

        /* The saved names match in any case, and JukeboxEditor's GAME tab resolves to DOA3. */
        static const char upper[] = "00\tdoa4\tTRACK.ADX\n01\tGAME\t00\n";
        write_file(path, upper, sizeof upper - 1u);
        recomp_jukebox_page_opened();
        CHECK(targets[0].album == doa4 && targets[0].track == track);
        CHECK(targets[1].album == 0 && targets[1].track == 0);
        CHECK(entry_byte(at) == 'Q');

        /* A track too big for the slot fails and leaves the working one. */
        page.album = (unsigned)doa4;
        page.track = (unsigned)huge;
        page.target = 0u;
        recomp_jukebox_confirm(ROW_TARGET);
        CHECK(targets[0].album == doa4 && targets[0].track == track);
        CHECK(entry_byte(at) == 'Q');
        CHECK(strstr(page.note, "does not fit") != NULL);

        /* A save keeps the lines it cannot place: an album that is missing for
           now, a music entry this disc does not have, and a player's comment. */
        static const char held[] =
            "# The Jukebox's assignments: the game's music slot<TAB>album<TAB>track file. Set in game.\n"
            "# A comment the player keeps.\n"
            "00\tDOAX\tkept.adx\n25\tDOA4\ttrack.adx\n";
        write_file(path, held, sizeof held - 1u);
        recomp_jukebox_page_opened();
        CHECK(targets[0].album == -1 && targets[0].track == -1);
        page.album = (unsigned)doa4;
        page.track = (unsigned)track;
        page.target = 1u;
        recomp_jukebox_confirm(ROW_TARGET);
        CHECK(targets[1].album == doa4 && targets[1].track == track);
        CHECK(entry_byte(second_at) == 'Q');
        (void)read_text(path, text, sizeof text);
        CHECK(strstr(text, "01\tDOA4\ttrack.adx") != NULL);
        CHECK(strstr(text, "00\tDOAX\tkept.adx") != NULL);
        CHECK(strstr(text, "25\tDOA4\ttrack.adx") != NULL);
        CHECK(strstr(text, "# A comment the player keeps.") != NULL);
        /* The save's own header is written once, not kept and written again. */
        CHECK(count_text(text, "# The Jukebox's assignments:") == 1u);
        CHECK(count_text(text, "00\tDOAX") == 1u);

        /* A comment longer than a 512-byte buffer: its tail looks like an
           assignment, but it stays one comment line and assigns nothing. */
        static char long_comment[640];
        memset(long_comment, 'x', 511u);
        long_comment[0] = '#';
        snprintf(long_comment + 511, sizeof long_comment - 511u, "01\tDOA4\ttrack.adx\n");
        write_file(path, long_comment, strlen(long_comment));
        recomp_jukebox_page_opened();
        CHECK(targets[1].album == -1 && targets[1].track == -1);
        page.target = 0u;
        recomp_jukebox_confirm(ROW_TARGET);
        (void)read_text(path, text, sizeof text);
        CHECK(strstr(text, long_comment) != NULL);

        /* A target the reloaded file no longer names plays its own music. */
        remove(path);
        recomp_jukebox_page_opened();
        CHECK(targets[0].album == -1 && targets[0].track == -1);
        CHECK(targets[1].album == -1 && targets[1].track == -1);
        CHECK(entry_byte(at) == 0x80u);
        CHECK(entry_byte(second_at) == 0x80u);

        /* IMPORT DISC starts the importer, or says where to import without one. */
        fake_available = false;
        recomp_jukebox_confirm(ROW_IMPORT);
        CHECK(import_starts == 0u && strstr(page.note, "launcher") != NULL);
        fake_available = true;
        recomp_jukebox_confirm(ROW_IMPORT);
        CHECK(import_starts == 1u && strstr(page.note, "disc image") != NULL);
        fake_busy = true;
        recomp_jukebox_confirm(ROW_IMPORT);
        CHECK(import_starts == 1u && strstr(page.note, "Wait") != NULL);
        fake_busy = false;
        CHECK(strcmp(recomp_jukebox_label(ROW_IMPORT), "IMPORT DISC") == 0);

        /* An import that ends reads the albums again: the new one is listed,
           the page stays on its album, and an assignment keeps its track. */
        page.album = (unsigned)doa4;
        page.track = (unsigned)track;
        page.target = 0u;
        recomp_jukebox_confirm(ROW_TARGET);
        CHECK(entry_byte(at) == 'Q');
        static const char doa2u_tracks[] = "song.adx\t-2\t-2\tSong\n";
        snprintf(path, sizeof path, "%s/doa2u", jukebox_root);
        make_folder(path);
        snprintf(path, sizeof path, "%s/doa2u/song.adx", jukebox_root);
        write_file(path, "RRRR", 4u);
        snprintf(path, sizeof path, "%s/doa2u/tracks.txt", jukebox_root);
        write_file(path, doa2u_tracks, sizeof doa2u_tracks - 1u);
        const int doa2u_before = find_album("DOA2U");
        CHECK(doa2u_before >= 0 && albums[doa2u_before].count == 0u);
        fake_import = RECOMP_JUKEBOX_IMPORT_DONE;
        snprintf(fake_line, sizeof fake_line, "Dead or Alive 2 Ultimate: 1 tracks in jukebox/doa2u");
        recomp_jukebox_pump();
        const int doa2u = find_album("DOA2U");
        CHECK(doa2u >= 0 && albums[doa2u].count == 1u);
        CHECK(page.album == (unsigned)find_album("DOA4"));
        CHECK(targets[0].album == find_album("DOA4") && targets[0].track == track);
        CHECK(entry_byte(at) == 'Q');
        CHECK(strstr(page.note, "Imported") != NULL && strstr(page.note, "Dead or Alive 2") != NULL);
        /* The result stays on the row after the page's note is gone. */
        recomp_jukebox_page_opened();
        CHECK(strcmp(recomp_jukebox_value(ROW_IMPORT), "Imported") == 0);
        /* One that fails says why and changes nothing. */
        fake_import = RECOMP_JUKEBOX_IMPORT_FAILED;
        snprintf(fake_line, sizeof fake_line, "Not a supported disc.");
        recomp_jukebox_pump();
        CHECK(strstr(page.note, "Not imported") != NULL && strstr(page.note, "Not a supported") != NULL);
        recomp_jukebox_page_opened();
        CHECK(strcmp(recomp_jukebox_value(ROW_IMPORT), "Not imported") == 0);
        CHECK(targets[0].album == find_album("DOA4") && entry_byte(at) == 'Q');
        /* Row labels and help say what each row does, in the assigned and original states. */
        CHECK(strcmp(recomp_jukebox_label(ROW_TARGET), "MUSIC SLOT") == 0);
        CHECK(strcmp(recomp_jukebox_label(ROW_ASSIGNED), "SLOT PLAYS") == 0);
        recomp_jukebox_choose(ROW_TARGET, 0u); /* clears the page note */
        CHECK(strstr(recomp_jukebox_help(ROW_ALBUM), "DOA3 music") != NULL);
        CHECK(strstr(recomp_jukebox_help(ROW_ASSIGNED), "Custom track set") != NULL);
        recomp_jukebox_confirm(ROW_ASSIGNED);
        recomp_jukebox_choose(ROW_TARGET, 0u);
        CHECK(targets[0].album < 0);
        CHECK(entry_byte(at) == 0x80u);
        CHECK(strstr(recomp_jukebox_help(ROW_ASSIGNED), "original music") != NULL);
        /* The next run starts with DOA2U empty again. */
        snprintf(path, sizeof path, "%s/doa2u/song.adx", jukebox_root);
        remove(path);
        snprintf(path, sizeof path, "%s/doa2u/tracks.txt", jukebox_root);
        remove(path);

        /* A reboot leaves nothing on: the disc's music until the next install. */
        recomp_jukebox_confirm(ROW_TARGET);
        recomp_jukebox_reset();
        CHECK(!assigning && !player.playing && entry_byte(at) == 0x80u);
        recomp_jukebox_install(false);
        CHECK(assigning && entry_byte(at) == 'Q');
    }
    recomp_jukebox_shutdown();
    recomp_afs_slots_shutdown();
}

/* A preview's own start names its album and track too, and mutes the game. */
static void test_preview_toast(void)
{
    const char *path = "jukebox-test-preview.adx";
    int16_t pcm[2u * 64u] = {0};
    size_t size = 0u;
    uint8_t *adx = recomp_adx_encode(pcm, 64u, 2u, 8000u, -1, -1, &size);
    CHECK(adx != NULL);
    if (adx == NULL) return;
    write_file(path, adx, size);
    free(adx);
    static Track track;
    static Album album;
    memset(&track, 0, sizeof track);
    memset(&album, 0, sizeof album);
    snprintf(track.path, sizeof track.path, "%s", path);
    snprintf(track.name, sizeof track.name, "Preview Song");
    album.tracks = &track;
    album.count = 1u;
    snprintf(album.tab, sizeof album.tab, "DOA3");
    albums[0] = album;
    album_count = 1u;
    toasts = 0u;
    play(0u, 0u);
    CHECK(player.playing && toasts == 1u && game_muted);
    CHECK(strcmp(toast_album, "DOA3") == 0 && strcmp(toast_track, "Preview Song") == 0);
    stop();
    CHECK(!game_muted);
    memset(&albums[0], 0, sizeof albums[0]);
    album_count = 0u;
    remove(path);
}

/* A large feed catch-up stays within audio_output's 160,000-byte submit cap. */
static void test_feed_cap(void)
{
    const char *path = "jukebox-test-feed-cap.adx";
    const uint32_t total_frames = 45000u;
    int16_t *pcm = calloc((size_t)total_frames * 2u, sizeof *pcm);
    CHECK(pcm != NULL);
    if (pcm == NULL) return;
    size_t size = 0u;
    uint8_t *adx = recomp_adx_encode(pcm, total_frames, 2u, 48000u, -1, -1, &size);
    free(pcm);
    CHECK(adx != NULL);
    if (adx == NULL) return;
    write_file(path, adx, size);
    free(adx);
    static Track track;
    static Album album;
    memset(&track, 0, sizeof track);
    memset(&album, 0, sizeof album);
    snprintf(track.path, sizeof track.path, "%s", path);
    snprintf(track.name, sizeof track.name, "Long Track");
    album.tracks = &track;
    album.count = 1u;
    snprintf(album.tab, sizeof album.tab, "DOA3");
    albums[0] = album;
    album_count = 1u;
    play(0u, 0u);
    CHECK(player.playing);
    /* 750 ms elapsed + 120 ms lead = 41,760 frames (> 40,000, leaving 130 ms before 1 s stall reset). */
    player.start_ms -= 750.0;
    allow_submit = true;
    last_submit_bytes = 0u;
    feed();
    allow_submit = false;
    CHECK(last_submit_bytes == 40000u * 4u && player.sent == 40000u);
    stop();
    memset(&albums[0], 0, sizeof albums[0]);
    album_count = 0u;
    remove(path);
}

int main(void)
{
    const char *root = "jukebox-test";
    album_count = 1u;
    player.playing = true;
    player.data = malloc(1u);
    player.album = 3u;
    advance();
    CHECK(!player.playing && resets == 1u);
    player.playing = true;
    player.data = malloc(1u);
    player.album = 0u;
    mode = MODE_SHUFFLE;
    advance();
    CHECK(!player.playing && resets == 2u);
    mode = MODE_REPEAT;

    /* A failed change leaves the target's assignment to its caller. */
    Track missing = {0};
    snprintf(missing.path, sizeof missing.path, "jukebox-test-missing-track.adx");
    snprintf(missing.name, sizeof missing.name, "Missing");
    albums[0].tracks = &missing;
    albums[0].count = 1u;
    Target target = {"00", "Kasumi", 0, 0, 0};
    CHECK(!apply(&target) && target.album == 0 && target.track == 0);
    albums[0].tracks = NULL;
    albums[0].count = 0u;
    album_count = 0u;

    char out[96];
    const char *name = "abcdefghijklmnopqrstuvwx\xc3\xa9\xc3\xa9";
    CHECK(strcmp(fit(out, sizeof out, name), name) == 0);
    fit(out, sizeof out, "abcdefghijklmnopqrstuv\xe6\x97\xa5\xc3\xa9\xc3\xa9-more");
    CHECK(strcmp(out, "abcdefghijklmnopqrstuv\xe6\x97\xa5...") == 0);
    char tiny[5];
    fit(tiny, sizeof tiny, "\xe6\x97\xa5\xe6\x97\xa5");
    CHECK(strcmp(tiny, "...") == 0);

    test_names(root);
    test_tracks(root);
#ifndef _WIN32
    test_known_folder_case(root); /* Windows folders match in any case themselves */
#endif
    test_target_names();
    test_disc_album("jukebox-test-disc");
    test_known_albums("jukebox-test-known");
    test_preview_toast();
    test_feed_cap();
    test_assignments(root);
    if (failures == 0u) printf("jukebox: ok\n");
    return failures != 0u;
}
