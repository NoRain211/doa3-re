/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "netplay_desync_dump.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

static int failures;

static void check(const char *what, bool ok)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL netplay desync dump: %s\n", what);
        ++failures;
    }
}

static std::uint32_t get32(const std::vector<std::uint8_t> &data, std::size_t at)
{
    return data[at] | data[at + 1u] << 8 | data[at + 2u] << 16 | static_cast<std::uint32_t>(data[at + 3u]) << 24;
}

static std::vector<std::vector<std::uint8_t>> dumps(const std::filesystem::path &folder)
{
    std::vector<std::vector<std::uint8_t>> found;
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator(folder, error)) {
        std::ifstream in(entry.path(), std::ios::binary);
        found.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    return found;
}

int main()
{
    constexpr std::size_t page = RECOMP_SNAPSHOT_PAGE_SIZE, pages = 4u, size = page * pages;
    std::vector<std::uint8_t> guest(size, 0u);
    for (std::size_t i = 0u; i < size; ++i) guest[i] = static_cast<std::uint8_t>(i * 7u);
    RecompGuestSnapshots ram{};
    check("snapshots", recomp_snapshots_init(&ram, guest.data(), size, false, 4u));
    // The second page's first 16 bytes are host-scheduled: hashed and dumped as zero.
    const RecompRamRange ignored[1] = {{page, page + 16u}};
    std::uint64_t hash = 0u;
    check("hash", recomp_snapshots_hash(&ram, ignored, 1u, &hash));

    RecompDesyncLog log;
    check("capture", log.capture(30u, hash, ram, ignored, 1u));
    check("an unconfirmed check waits", !log.confirm(29u, nullptr, nullptr));
    std::uint32_t frame = 0u;
    std::uint64_t confirmed = 0u;
    check("confirmed once the pads arrive", log.confirm(30u, &frame, &confirmed) && frame == 30u &&
        confirmed == hash && !log.confirm(30u, nullptr, nullptr));

    // Frame 60 changes one byte of the last page; the image takes the changed page only.
    guest[3u * page + 5u] ^= 0xffu;
    check("save", recomp_snapshots_save(&ram));
    check("rehash", recomp_snapshots_hash(&ram, ignored, 1u, &hash));
    check("capture again", log.capture(60u, hash, ram, ignored, 1u) && log.confirm(60u, nullptr, nullptr));

    const std::filesystem::path logs = std::filesystem::temp_directory_path() / "recomp-desync-dump-test";
    std::error_code error;
    std::filesystem::remove_all(logs, error);
    RecompDesyncDumpMeta meta;
    meta.player = 1u;
    meta.session = 2u;
    meta.currentFrame = 75u;
    meta.comparedFrame = 60u;
    meta.digest = "build";
    check("written", log.writeDump(logs, meta));
    std::vector<std::vector<std::uint8_t>> written = dumps(logs);
    check("one dump", written.size() == 1u);
    if (written.size() == 1u) {
        const std::vector<std::uint8_t> &d = written[0];
        constexpr std::size_t header = 4u + 5u * 4u + 8u + 4u + 8u + 4u + 64u + 5u * 4u;
        const std::size_t record = 4u + 8u + pages * 8u;
        check("magic", d.size() > header && std::memcmp(d.data(), "D3DS", 4u) == 0 && get32(d, 4u) == 1u);
        check("not report-only", get32(d, 8u) == 0u && get32(d, 12u) == 1u && get32(d, 20u) == 60u);
        const std::size_t sizes = header - 20u;
        check("layout", get32(d, sizes) == size && get32(d, sizes + 4u) == page && get32(d, sizes + 8u) == 1u &&
            get32(d, sizes + 12u) == 2u && get32(d, sizes + 16u) == 60u);
        check("size", d.size() == header + 8u + 2u * record + size);
        const std::size_t records = header + 8u;
        check("oldest record first", get32(d, records) == 30u && get32(d, records + record) == 60u);
        const std::uint8_t *image = d.data() + header + 8u + 2u * record;
        bool masked = true;
        for (std::size_t i = page; i < page + 16u; ++i) masked = masked && image[i] == 0u;
        check("ignored bytes are zero", masked);
        check("unchanged bytes kept", image[0] == guest[0] && image[page + 16u] == guest[page + 16u]);
        check("changed page taken", image[3u * page + 5u] == guest[3u * page + 5u]);
    }

    // A desync dump per check up to four a boot; one report-only dump.
    for (int i = 0; i < 6; ++i) (void)log.writeDump(logs, meta);
    check("at most four desync dumps a boot", dumps(logs).size() == RecompDesyncLog::maxDumpsPerBoot);
    meta.reportOnly = true;
    check("a report-only dump", log.writeDump(logs, meta));
    check("only one report-only dump", !log.writeDump(logs, meta));

    // A new session keeps no checks, so it writes nothing until it confirms one.
    RecompDesyncLog fresh;
    fresh.resetSession();
    check("nothing to write without checks", !fresh.writeDump(logs, RecompDesyncDumpMeta{}));
    check("no hash table, no capture", !fresh.capture(1u, 0u, RecompGuestSnapshots{}, nullptr, 0u));

    std::filesystem::remove_all(logs, error);
    recomp_snapshots_free(&ram);
    if (failures == 0) std::puts("PASS netplay desync dump keeps confirmed checks and a masked image");
    return failures == 0 ? 0 : 1;
}
