#pragma once

#include "core/search/exclusions.h"
#include "core/search/query.h"
#include "core/search/thread_pool.h"
#include "core/search/types.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace uf::core::search {

struct EntryCounts {
    std::uint64_t files = 0;
    std::uint64_t folders = 0;
    std::uint64_t roots = 0;
    std::uint64_t hidden = 0;
    std::uint64_t system = 0;

    [[nodiscard]] std::uint64_t active() const noexcept {
        return files + folders + roots;
    }
};

struct EntryView {
    std::wstring name;
    std::wstring path;
    std::wstring location;
    std::wstring volume_root;
    bool folder = false;
    bool hidden = false;
    bool system = false;
    bool root = false;
    unsigned depth = 0;
};

/// In-memory name index shared by the MFT builder, the folder fallback and the
/// live USN reader. One shared_mutex guards structure; queries hold it shared
/// for the duration of a scan so pointers into the name arena stay valid.
class FileIndex {
public:
    FileIndex();
    ~FileIndex();

    FileIndex(const FileIndex&) = delete;
    FileIndex& operator=(const FileIndex&) = delete;

    void Clear();

    /// Adds a volume root entry and returns the volume id. Safe to call while
    /// building; adding the same root twice returns the existing id.
    std::uint32_t AddVolume(VolumeInfo info);

    /// Inserts or updates one MFT/USN record. Returns false for empty names and
    /// for the NTFS root record, which AddVolume already installed.
    bool AddRecord(std::uint32_t volume, std::uint64_t frn, std::uint64_t parent_frn,
                   std::wstring_view name, std::uint32_t attributes);

    /// Inserts one path from a recursive folder scan, creating missing parents.
    void AddPath(std::wstring_view full_path, bool directory, std::uint32_t attributes = 0);

    /// Resolves parent references and depths after a bulk build.
    void Finalize();
    /// Drops the temporary folder-scan map after a folder build.
    void FinalizePaths();

    bool RemoveRecord(std::uint32_t volume, std::uint64_t frn);
    void ResolvePending();

    void SetVolumeJournal(std::uint32_t volume, std::uint64_t journal_id,
                          std::uint64_t cached_usn, std::uint64_t next_usn,
                          std::uint64_t first_usn);

    [[nodiscard]] std::uint64_t revision() const noexcept;
    [[nodiscard]] EntryCounts counts() const;
    [[nodiscard]] std::vector<VolumeInfo> volumes() const;
    [[nodiscard]] std::size_t entry_count() const;

    [[nodiscard]] SearchResults Search(const Query& query, Filter filter, SortMode sort,
                                       std::size_t limit, bool show_hidden,
                                       std::uint64_t generation,
                                       const ExclusionRules& exclusions = {}) const;

    [[nodiscard]] bool info_of(EntryIndex entry, EntryView& view) const;
    [[nodiscard]] std::wstring path_of(EntryIndex entry) const;
    [[nodiscard]] std::wstring name_of(EntryIndex entry) const;

    bool Save(const std::wstring& path) const;
    bool Load(const std::wstring& path);

private:
    struct Entry {
        std::uint64_t frn = 0;
        std::uint32_t parent = kInvalidEntry;
        std::uint32_t name_offset = 0;
        std::uint16_t name_length = 0;
        std::uint16_t depth = 0;
        std::uint8_t flags = 0;
        std::uint8_t volume = 0;
    };

    class FrnMap;

    [[nodiscard]] static std::uint64_t entry_key(std::uint32_t volume, std::uint64_t frn);
    [[nodiscard]] static bool is_root_flag(const Entry& entry);
    [[nodiscard]] static bool is_deleted(const Entry& entry);
    [[nodiscard]] static bool is_folder(const Entry& entry);

    std::uint32_t add_volume_locked(VolumeInfo info);
    std::uint32_t append_entry_locked(std::uint32_t volume, std::uint64_t frn,
                                      std::uint64_t parent_frn, std::wstring_view name,
                                      std::uint8_t flags, bool track_parent);
    void update_counts_for(const Entry& entry, int delta);
    [[nodiscard]] std::wstring_view name_view(const Entry& entry) const;
    [[nodiscard]] std::wstring build_path_locked(EntryIndex entry) const;
    [[nodiscard]] std::wstring build_location_locked(EntryIndex entry) const;
    [[nodiscard]] bool matches_paths_locked(const Entry& entry, const Query& query) const;
    void resolve_parents_locked();
    void assign_depths_locked();

    mutable std::shared_mutex mutex_;
    std::vector<Entry> entries_;
    std::vector<wchar_t> names_;
    std::vector<VolumeInfo> volumes_;
    std::vector<EntryIndex> volume_roots_;
    std::vector<std::uint64_t> parent_frns_;
    std::unique_ptr<FrnMap> frn_map_;
    std::unordered_map<std::wstring, EntryIndex> path_map_;
    std::unordered_map<EntryIndex, std::uint64_t> pending_parents_;
    std::uint64_t next_synthetic_frn_ = 1;
    EntryCounts counts_;
    std::atomic<std::uint64_t> revision_{ 0 };
    mutable ThreadPool pool_;
};

} // namespace uf::core::search
