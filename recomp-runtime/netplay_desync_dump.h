/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef RECOMP_NETPLAY_DESYNC_DUMP_H
#define RECOMP_NETPLAY_DESYNC_DUMP_H

/* Desync diagnostics for tools/desync_diff.py: each confirmed check frame's
   per-page hashes of masked guest RAM, kept from the rollback ring's own hash
   pass, and one masked RAM image as of the newest check, brought up to date by
   copying only the pages whose hash changed. A desync writes them to a dump. */

#include "guest_snapshot.h"
#include "netplay.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct RecompDesyncDumpMeta {
    bool reportOnly = false; // the frame-1 check: guest RAM differed before the session
    std::uint32_t session = 0u;
    std::uint32_t player = 0u;
    std::uint32_t currentFrame = 0u;
    std::uint32_t comparedFrame = 0u;
    std::uint64_t localHash = 0u;
    std::uint32_t peerFrame = 0u;
    std::uint64_t peerHash = 0u;
    std::uint32_t rollbacks = 0u;
    std::string digest;
};

class RecompDesyncLog {
public:
    static constexpr unsigned maxDumpsPerBoot = 4u;
    static constexpr unsigned maxReportDumpsPerBoot = 1u;

    /* Forgets the last session's checks; keeps the buffers and the per-boot dump caps. */
    void resetSession();
    /* After the ring hashed frame (recomp_rollback_ring_hash with ignored):
       stages its page hashes and copies the pages that changed into the image.
       False when ram has no page hashes or memory runs out. */
    bool capture(std::uint32_t frame, std::uint64_t hash, const RecompGuestSnapshots &ram,
        const RecompRamRange *ignored, std::size_t ignoredCount);
    /* Moves the staged check into the confirmed ring once remoteCount reaches its frame. */
    bool confirm(std::uint32_t remoteCount, std::uint32_t *frameOut, std::uint64_t *hashOut);
    /* Writes the confirmed checks and the image to
       <logs>/desync-<unix>-s<session>-f<frame>-p<player>-d<n>.bin, at most
       maxDumpsPerBoot (maxReportDumpsPerBoot for report-only ones) per boot.
       Diagnostics only: errors are logged and play goes on. */
    bool writeDump(const std::filesystem::path &logs, const RecompDesyncDumpMeta &meta);

private:
    struct Record {
        std::uint32_t frame = 0u;
        std::uint64_t hash = 0u;
        std::vector<std::uint64_t> pages;
    };

    Record pending_{};
    Record ring_[RECOMP_NETPLAY_CHECKS]{};
    std::uint32_t ringCount_ = 0u;
    // Masked guest RAM as of imageFrame_, and the page hashes it holds.
    std::vector<std::uint8_t> image_;
    std::vector<std::uint64_t> imagePages_;
    bool imageValid_ = false;
    std::uint32_t imageFrame_ = 0u;
    std::size_t pageSize_ = 0u;
    std::vector<RecompRamRange> ignored_;
    unsigned dumpsWritten_ = 0u;
    unsigned reportDumpsWritten_ = 0u;
    unsigned dumpSeq_ = 0u;
};

#endif
