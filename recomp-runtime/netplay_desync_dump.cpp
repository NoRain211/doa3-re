/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "netplay_desync_dump.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <new>

void RecompDesyncLog::resetSession()
{
    pending_.frame = 0u;
    ringCount_ = 0u;
    for (Record &slot : ring_) slot.frame = 0u;
}

bool RecompDesyncLog::capture(std::uint32_t frame, std::uint64_t hash, const RecompGuestSnapshots &ram,
    const RecompRamRange *ignored, std::size_t ignoredCount)
{
    if (ram.page_hashes == nullptr || ram.shadow == nullptr) return false;
    const std::size_t page = RECOMP_SNAPSHOT_PAGE_SIZE;
    const std::size_t pages = ram.size / page;
    try {
        if (image_.size() != ram.size) {
            image_.assign(ram.size, 0u);
            imagePages_.assign(pages, 0u);
            imageValid_ = false;
        }
        pending_.pages.assign(ram.page_hashes, ram.page_hashes + pages);
        ignored_.assign(ignored, ignored + ignoredCount);
    } catch (const std::bad_alloc &) {
        image_.clear();
        imageValid_ = false;
        return false;
    }
    pageSize_ = page;
    // A page whose masked hash is unchanged already holds its masked bytes; a fight frame changes a few hundred.
    for (std::size_t p = 0u; p < pages; ++p) {
        if (imageValid_ && imagePages_[p] == ram.page_hashes[p]) continue;
        std::memcpy(image_.data() + p * page, ram.shadow + p * page, page);
        imagePages_[p] = ram.page_hashes[p];
    }
    for (std::size_t i = 0u; i < ignoredCount; ++i) {
        const std::size_t stop = std::min(ignored[i].stop, image_.size());
        if (ignored[i].start < stop) std::memset(image_.data() + ignored[i].start, 0, stop - ignored[i].start);
    }
    imageValid_ = true;
    imageFrame_ = frame;
    pending_.hash = hash;
    pending_.frame = frame;
    return true;
}

bool RecompDesyncLog::confirm(std::uint32_t remoteCount, std::uint32_t *frameOut, std::uint64_t *hashOut)
{
    if (pending_.frame == 0u || remoteCount < pending_.frame) return false;
    Record &slot = ring_[ringCount_++ % RECOMP_NETPLAY_CHECKS];
    slot.frame = pending_.frame;
    slot.hash = pending_.hash;
    std::swap(slot.pages, pending_.pages);
    if (frameOut != nullptr) *frameOut = pending_.frame;
    if (hashOut != nullptr) *hashOut = pending_.hash;
    pending_.frame = 0u;
    return true;
}

/* Format v1 (read by tools/desync_diff.py), little-endian integers, no padding:
     char magic[4] = "D3DS"; u32 version = 1, report_only, player, current_frame,
     compared_frame; u64 local_hash (this side's hash of peer_frame, 0 when not held);
     u32 peer_frame; u64 peer_hash; u32 rollbacks; char digest[64] (the build digest, zero padded);
     u32 ram_size, page_size, ignored_count, record_count, image_frame;
     ignored_count * {u32 start, stop}; then record_count records, oldest first:
     {u32 frame; u64 hash; u64 page_hash[ram_size / page_size]};
     then u8 image[ram_size], guest RAM as of image_frame with the ignored ranges zeroed
     (no image when image_frame is 0). */
bool RecompDesyncLog::writeDump(const std::filesystem::path &logs, const RecompDesyncDumpMeta &meta)
{
    if (logs.empty() || pageSize_ == 0u) return false;
    unsigned &budget = meta.reportOnly ? reportDumpsWritten_ : dumpsWritten_;
    const unsigned cap = meta.reportOnly ? maxReportDumpsPerBoot : maxDumpsPerBoot;
    if (budget >= cap) return false;
    const std::size_t pages = image_.size() / pageSize_;
    std::uint32_t records = 0u;
    for (const Record &slot : ring_)
        if (slot.frame != 0u && slot.pages.size() == pages) ++records;
    if (records == 0u) return false;
    ++budget;
    ++dumpSeq_;
    const long long now = static_cast<long long>(std::time(nullptr));
    std::error_code error;
    std::filesystem::create_directories(logs, error);
    char name[96]{};
    std::filesystem::path target;
    for (unsigned suffix = 0u; suffix < 64u; ++suffix) {
        if (suffix == 0u) {
            std::snprintf(name, sizeof name, "desync-%lld-s%u-f%u-p%u-d%u.bin", now, meta.session,
                meta.comparedFrame, meta.player, dumpSeq_);
        } else {
            std::snprintf(name, sizeof name, "desync-%lld-s%u-f%u-p%u-d%u-%u.bin", now, meta.session,
                meta.comparedFrame, meta.player, dumpSeq_, suffix + 1u);
        }
        target = logs / name;
        error.clear();
        if (!std::filesystem::exists(target, error)) break;
    }
    std::ofstream out(target, std::ios::binary);
    const auto put = [&out](const void *data, std::size_t size) {
        out.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
    };
    const auto put32 = [&put](std::uint32_t value) {
        const std::uint8_t bytes[4] = {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8),
            static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 24)};
        put(bytes, sizeof bytes);
    };
    const auto put64 = [&put32](std::uint64_t value) {
        put32(static_cast<std::uint32_t>(value));
        put32(static_cast<std::uint32_t>(value >> 32));
    };
    char digest[64]{};
    std::memcpy(digest, meta.digest.data(), std::min(meta.digest.size(), sizeof digest));
    put("D3DS", 4u);
    for (const std::uint32_t value : {1u, meta.reportOnly ? 1u : 0u, meta.player, meta.currentFrame,
            meta.comparedFrame})
        put32(value);
    put64(meta.localHash);
    put32(meta.peerFrame);
    put64(meta.peerHash);
    put32(meta.rollbacks);
    put(digest, sizeof digest);
    const std::uint32_t imageFrame = imageValid_ ? imageFrame_ : 0u;
    for (const std::uint32_t value : {static_cast<std::uint32_t>(image_.size()), static_cast<std::uint32_t>(pageSize_),
            static_cast<std::uint32_t>(ignored_.size()), records, imageFrame})
        put32(value);
    for (const RecompRamRange &range : ignored_)
        put32(static_cast<std::uint32_t>(range.start)), put32(static_cast<std::uint32_t>(range.stop));
    for (std::uint32_t k = 0u; k < RECOMP_NETPLAY_CHECKS; ++k) {
        const Record &slot = ring_[(ringCount_ + k) % RECOMP_NETPLAY_CHECKS]; // oldest first
        if (slot.frame == 0u || slot.pages.size() != pages) continue;
        put32(slot.frame);
        put64(slot.hash);
        for (const std::uint64_t pageHash : slot.pages) put64(pageHash);
    }
    if (imageFrame != 0u) put(image_.data(), image_.size());
    out.close();
    if (!out) {
        std::fprintf(stderr, "recomp netplay: desync dump could not be written to play-logs/%s\n", name);
        return false;
    }
    std::fprintf(stderr, "recomp netplay: desync dump went to play-logs/%s\n", name);
    return true;
}
