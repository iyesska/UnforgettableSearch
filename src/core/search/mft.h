#pragma once

#include "core/search/index.h"
#include "core/search/types.h"

#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace uf::core::search {

struct JournalInfo {
    std::uint64_t journal_id = 0;
    std::uint64_t first_usn = 0;
    std::uint64_t next_usn = 0;
    std::uint64_t max_usn = 0;
    std::uint64_t maximum_record_size = 0;
    std::uint64_t delta_alloc_size = 0;
};

struct MftResult {
    bool ok = false;
    bool canceled = false;
    bool access_denied = false;
    bool unsupported_version = false;
    std::uint64_t records = 0;
    DWORD error = 0;
};

struct CatchUpResult {
    bool ok = false;
    bool canceled = false;
    bool access_denied = false;
    bool needs_rebuild = false;
    std::uint64_t applied = 0;
    std::uint64_t next_usn = 0;
    std::uint64_t journal_id = 0;
    DWORD error = 0;
};

/// Fixed NTFS volumes that can be enumerated through the MFT.
[[nodiscard]] std::vector<VolumeInfo> enumerate_ntfs_volumes();

[[nodiscard]] bool query_journal(const std::wstring& device, JournalInfo& info, DWORD& error);

MftResult enumerate_mft(FileIndex& index, std::uint32_t volume_id, const VolumeInfo& volume,
                        const std::function<bool()>& should_stop,
                        const std::function<void(std::uint64_t records)>& progress);

/// Replays journal records from `start_usn` to the current end. Used both for
/// live updates and for closing the gap between a cache and the present.
CatchUpResult catch_up(FileIndex& index, std::uint32_t volume_id, const VolumeInfo& volume,
                       std::uint64_t start_usn, const std::function<bool()>& should_stop = {});

// Exposed for tests: parses one USN_RECORD_V2 at the front of `data`.
struct ParsedUsnRecord {
    std::uint64_t frn = 0;
    std::uint64_t parent_frn = 0;
    std::uint64_t usn = 0;
    std::uint32_t reason = 0;
    std::uint32_t attributes = 0;
    std::wstring name;
};

bool parse_usn_record(const std::uint8_t* data, std::size_t size, ParsedUsnRecord& record,
                      std::size_t& consumed, bool& unsupported_version);

} // namespace uf::core::search
