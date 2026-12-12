/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#endif
#include "afs_slots.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static SRWLOCK slots_lock = SRWLOCK_INIT;
static void lock(void) { AcquireSRWLockExclusive(&slots_lock); }
static void unlock(void) { ReleaseSRWLockExclusive(&slots_lock); }
static int seek64(FILE *file, uint64_t at) { return _fseeki64(file, (__int64)at, SEEK_SET); }
static uint64_t size64(FILE *file)
{
    if (_fseeki64(file, 0, SEEK_END) != 0) return 0u;
    const __int64 size = _ftelli64(file);
    return size > 0 ? (uint64_t)size : 0u;
}
#else
#include <pthread.h>
#include <sys/types.h>
static pthread_mutex_t slots_lock = PTHREAD_MUTEX_INITIALIZER;
static void lock(void) { pthread_mutex_lock(&slots_lock); }
static void unlock(void) { pthread_mutex_unlock(&slots_lock); }
static int seek64(FILE *file, uint64_t at) { return fseeko(file, (off_t)at, SEEK_SET); }
static uint64_t size64(FILE *file)
{
    if (fseeko(file, 0, SEEK_END) != 0) return 0u;
    const off_t size = ftello(file);
    return size > 0 ? (uint64_t)size : 0u;
}
#endif

enum {
    SECTOR = 2048u,
    MAX_ENTRIES = 4096u,
    MAX_SOURCES = 64u, /* files assigned since install; the archive is source 0 */
    PATH_SIZE = 1024u,
};

typedef struct Source { char path[PATH_SIZE]; FILE *file; uint64_t size; } Source;
/* What a slot plays: part of a source file. */
typedef struct Span { unsigned source; uint64_t offset, size; } Span;
typedef struct Slot { Span original, wanted, playing; } Slot;

static Source sources[MAX_SOURCES];
static unsigned source_count;
static Slot *slots;
static unsigned entry_count;
static uint8_t *header;          /* the rewritten table and what follows it, to the first entry */
static uint64_t header_size, slot_size, archive_size, overlay_size, reserved;
static bool enabled = true;
static unsigned writers;
static int last_started = -1;
static RecompAfsSlotsEntryStart entry_start;

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint64_t align_up(uint64_t v) { return (v + SECTOR - 1u) / SECTOR * SECTOR; }

static void release(void)
{
    for (unsigned i = 0u; i < source_count; ++i) if (sources[i].file != NULL) fclose(sources[i].file);
    memset(sources, 0, sizeof sources);
    source_count = 0u;
    free(slots);
    free(header);
    slots = NULL;
    header = NULL;
    entry_count = 0u;
    header_size = slot_size = archive_size = overlay_size = 0u;
    last_started = -1;
}

void recomp_afs_slots_reserve(uint64_t size)
{
    lock();
    if (size > reserved) reserved = size;
    unlock();
}

bool recomp_afs_slots_install(const char *archive_path)
{
    lock();
    release();
    FILE *file = archive_path != NULL && strlen(archive_path) < PATH_SIZE ? fopen(archive_path, "rb") : NULL;
    uint8_t head[8];
    const uint64_t size = file != NULL ? size64(file) : 0u;
    bool ok = file != NULL && seek64(file, 0u) == 0 && fread(head, 1u, sizeof head, file) == sizeof head &&
        memcmp(head, "AFS\0", 4u) == 0;
    const uint32_t count = ok ? le32(head + 4) : 0u;
    ok = ok && count > 0u && count <= MAX_ENTRIES;
    /* The table and the pair after it, which a nameless archive leaves zero. */
    const size_t table_size = 8u + 8u * ((size_t)count + 1u);
    uint8_t *table = ok ? malloc(table_size) : NULL;
    ok = table != NULL && seek64(file, 0u) == 0 && fread(table, 1u, table_size, file) == table_size;
    uint64_t data_start = UINT64_MAX, largest = 0u;
    for (uint32_t i = 0u; ok && i < count; ++i) {
        const uint64_t offset = le32(table + 8u + 8u * i), length = le32(table + 12u + 8u * i);
        if (length == 0u) continue;
        if (offset < table_size || offset + length > size) ok = false;
        if (offset < data_start) data_start = offset;
        if (length > largest) largest = length;
    }
    ok = ok && data_start != UINT64_MAX;
    if (ok && (le32(table + 8u + 8u * count) != 0u || le32(table + 12u + 8u * count) != 0u)) {
        /* A name table would still point into the old layout. */
        fprintf(stderr, "recomp afs slots: %s has a name table; not overlaid\n", archive_path);
        ok = false;
    }
    if (ok) {
        header_size = align_up(data_start);
        slot_size = align_up(largest > reserved ? largest : reserved);
        overlay_size = header_size + slot_size * count;
        if (overlay_size > 0xffffffffull) {
            fprintf(stderr, "recomp afs slots: %s would pass 4 GB; not overlaid\n", archive_path);
            ok = false;
        }
    }
    header = ok ? calloc(1u, (size_t)header_size) : NULL;
    slots = ok ? calloc(count, sizeof *slots) : NULL;
    ok = header != NULL && slots != NULL && seek64(file, 0u) == 0 &&
        fread(header, 1u, (size_t)data_start, file) == (size_t)data_start;
    if (ok) {
        snprintf(sources[0].path, sizeof sources[0].path, "%s", archive_path);
        sources[0].file = file;
        sources[0].size = size;
        source_count = 1u;
        file = NULL;
        entry_count = count;
        archive_size = size;
        for (uint32_t i = 0u; i < count; ++i) {
            const uint32_t offset = le32(table + 8u + 8u * i), length = le32(table + 12u + 8u * i);
            slots[i].original = slots[i].wanted = slots[i].playing = (Span){0u, offset, length};
            if (length == 0u) continue; /* an empty entry keeps its table values */
            put_le32(header + 8u + 8u * i, (uint32_t)(header_size + slot_size * i));
            put_le32(header + 12u + 8u * i, (uint32_t)slot_size);
        }
        fprintf(stderr, "recomp afs slots: %u entries in %llu-byte slots\n", count, (unsigned long long)slot_size);
    } else {
        if (file != NULL) fclose(file);
        release();
    }
    free(table);
    unlock();
    return ok;
}

void recomp_afs_slots_shutdown(void)
{
    lock();
    release();
    reserved = 0u;
    enabled = true;
    writers = 0u;
    entry_start = NULL;
    unlock();
}

static uint64_t locked(const uint64_t *value)
{
    lock();
    const uint64_t copy = *value;
    unlock();
    return copy;
}
unsigned recomp_afs_slots_count(void) { lock(); const unsigned count = entry_count; unlock(); return count; }
uint64_t recomp_afs_slots_slot_size(void) { return locked(&slot_size); }
uint64_t recomp_afs_slots_archive_size(void) { return locked(&archive_size); }
uint64_t recomp_afs_slots_size(void) { return locked(&overlay_size); }

bool recomp_afs_slots_entry(unsigned index, uint64_t *offset, uint64_t *size)
{
    lock();
    const bool ok = index < entry_count;
    if (ok) {
        *offset = slots[index].original.offset;
        *size = slots[index].original.size;
    }
    unlock();
    return ok;
}

/* The source for path, opened once and kept until shutdown. */
static int source_of(const char *path)
{
    for (unsigned i = 0u; i < source_count; ++i)
        if (strcmp(sources[i].path, path) == 0) return (int)i;
    if (source_count == MAX_SOURCES || strlen(path) >= PATH_SIZE) return -1;
    FILE *file = fopen(path, "rb");
    if (file == NULL) return -1;
    Source *s = &sources[source_count];
    snprintf(s->path, sizeof s->path, "%s", path);
    s->file = file;
    s->size = size64(file);
    return (int)source_count++;
}

bool recomp_afs_slots_assign(unsigned index, const char *source_path, uint64_t offset, uint64_t size)
{
    lock();
    bool ok = index < entry_count && slots[index].original.size != 0u;
    if (ok && source_path == NULL) {
        slots[index].wanted = slots[index].original;
    } else if (ok) {
        const int source = source_of(source_path);
        ok = source >= 0 && offset < sources[source].size;
        if (ok && (size == 0u || size > sources[source].size - offset)) size = sources[source].size - offset;
        ok = ok && size <= slot_size;
        if (ok) slots[index].wanted = (Span){(unsigned)source, offset, size};
    }
    unlock();
    return ok;
}

void recomp_afs_slots_enable(bool on)
{
    lock();
    enabled = on;
    last_started = -1;
    unlock();
}

void recomp_afs_slots_set_entry_start_cb(RecompAfsSlotsEntryStart cb)
{
    lock();
    entry_start = cb;
    last_started = -1;
    unlock();
}

/* Reads a span's bytes; zeros past its end or where its file came up short. */
static bool read_span(const Span *span, uint64_t at, uint8_t *out, uint32_t want)
{
    uint32_t got = 0u;
    if (at < span->size) {
        const uint64_t left = span->size - at;
        const uint32_t part = left < want ? (uint32_t)left : want;
        FILE *file = sources[span->source].file;
        if (seek64(file, span->offset + at) != 0) return false;
        got = (uint32_t)fread(out, 1u, part, file);
        if (got < part && ferror(file)) { clearerr(file); return false; }
    }
    memset(out + got, 0, want - got);
    return true;
}

bool recomp_afs_slots_read(uint64_t offset, void *buffer, uint32_t length, uint32_t *read)
{
    uint8_t *out = buffer;
    int started = -1;
    bool ok = true;
    *read = 0u;
    lock();
    if (entry_count == 0u) ok = false;
    if (ok && offset < overlay_size && length > overlay_size - offset) length = (uint32_t)(overlay_size - offset);
    while (ok && offset < overlay_size && *read < length) {
        const uint64_t at = offset + *read;
        uint32_t want = length - *read;
        if (at < header_size) {
            if (want > header_size - at) want = (uint32_t)(header_size - at);
            memcpy(out + *read, header + at, want);
        } else {
            const unsigned index = (unsigned)((at - header_size) / slot_size);
            const uint64_t within = (at - header_size) % slot_size;
            if (want > slot_size - within) want = (uint32_t)(slot_size - within);
            Slot *slot = &slots[index];
            if (within == 0u) {
                /* A track starting: the assignment plays from here. */
                slot->playing = enabled ? slot->wanted : slot->original;
                if (enabled && (int)index != last_started) started = last_started = (int)index;
            }
            ok = read_span(enabled ? &slot->playing : &slot->original, within, out + *read, want);
        }
        if (ok) *read += want;
    }
    const RecompAfsSlotsEntryStart cb = entry_start;
    unlock();
    if (started >= 0 && cb != NULL) cb((unsigned)started);
    return ok;
}

/* ---- The open guard ---------------------------------------------------- */

static const char *base_name(const char *path)
{
    const char *name = path;
    for (const char *c = path; *c != '\0'; ++c) if (*c == '/' || *c == '\\') name = c + 1;
    return name;
}

static bool same_text(const char *a, const char *b, size_t n)
{
    for (size_t i = 0u; i < n; ++i) {
        const char x = a[i] == '\\' ? '/' : (char)tolower((unsigned char)a[i]);
        if (x != b[i]) return false;
    }
    return true;
}

bool recomp_afs_slots_is_archive(const char *host_path)
{
    if (host_path == NULL) return false;
    const char *name = base_name(host_path);
    return strlen(name) == 7u && same_text(name, "bgm.afs", 7u);
}

/* The Z: copy: <disc>/.recomp-storage/partition5/bgm.afs. */
static bool cache_copy(const char *host_path)
{
    static const char folder[] = "/.recomp-storage/partition5/";
    const size_t n = sizeof folder - 1u;
    if (!recomp_afs_slots_is_archive(host_path)) return false;
    const char *name = base_name(host_path);
    return (size_t)(name - host_path) >= n && same_text(name - n, folder, n);
}

bool recomp_afs_slots_open_writes(uint32_t desired_access)
{
    /* GENERIC_WRITE, GENERIC_ALL, FILE_WRITE_DATA, FILE_APPEND_DATA,
       FILE_WRITE_EA, FILE_WRITE_ATTRIBUTES, DELETE, WRITE_DAC, WRITE_OWNER. */
    const uint32_t writes = 0x40000000u | 0x10000000u | 0x00000002u | 0x00000004u |
        0x00000010u | 0x00000100u | 0x00010000u | 0x00040000u | 0x00080000u;
    return (desired_access & writes) != 0u;
}

void recomp_afs_slots_writer(bool opened)
{
    lock();
    if (opened) ++writers;
    else if (writers > 0u) --writers;
    unlock();
}

bool recomp_afs_slots_attach(const char *host_path, uint64_t host_size)
{
    lock();
    const bool attach = entry_count != 0u && enabled && writers == 0u && host_size == archive_size &&
        cache_copy(host_path);
    unlock();
    return attach;
}
