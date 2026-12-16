#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace uf::core::search {

using EntryIndex = std::uint32_t;
inline constexpr EntryIndex kInvalidEntry = 0xFFFFFFFFu;

enum class IndexSource {
    None,
    Mft,
    Folders,
};

enum class Filter {
    All,
    Files,
    Folders,
    Apps,
};

enum class SortMode {
    Relevance,
    Name,
    Kind,
};

struct VolumeInfo {
    std::wstring device;  // device path such as \\.\C:
    std::wstring root;    // mount root such as C:\ (with trailing separator)
    std::wstring label;
    std::uint64_t serial = 0;
    std::uint64_t journal_id = 0;
    std::uint64_t cached_usn = 0;
    std::uint64_t next_usn = 0;
    std::uint64_t first_usn = 0;
    std::uint64_t entries = 0;
    bool ntfs = false;
};

struct SearchResultItem {
    EntryIndex entry = kInvalidEntry;
    std::wstring name;
    std::wstring path;
    std::wstring location;
    bool folder = false;
    bool app_entry = false;
    int score = 0;
    std::wstring app_target;  // optional, for shortcuts that resolve to an executable
};

struct SearchResults {
    std::uint64_t generation = 0;
    std::wstring query;
    Filter filter = Filter::All;
    std::vector<SearchResultItem> items;
    std::uint64_t total_matches = 0;
    std::uint64_t scanned = 0;
    double elapsed_ms = 0.0;
    bool truncated = false;
};

struct IndexProgress {
    enum class Phase {
        Idle,
        LoadingCache,
        ReadingMft,
        ReadingFolders,
        CatchingUp,
        Ready,
        Error,
        WaitingForElevation,
    };

    Phase phase = Phase::Idle;
    IndexSource source = IndexSource::None;
    std::wstring volume;
    std::wstring detail;
    std::uint64_t files = 0;
    std::uint64_t folders = 0;
    std::uint64_t apps = 0;
    std::uint64_t volumes = 0;
    std::uint64_t excluded = 0;
    double elapsed_ms = 0.0;
    bool elevated = false;
    bool can_reindex = false;
    bool live_updates = false;
};

} // namespace uf::core::search
