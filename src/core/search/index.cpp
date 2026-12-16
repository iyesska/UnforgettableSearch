#include "core/search/index.h"

#include "core/search/exclusions.h"
#include "core/search/query.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <queue>
#include <vector>

namespace uf::core::search {
namespace {

constexpr std::uint8_t kFlagFolder = 1U << 0U;
constexpr std::uint8_t kFlagDeleted = 1U << 1U;
constexpr std::uint8_t kFlagHidden = 1U << 2U;
constexpr std::uint8_t kFlagSystem = 1U << 3U;
constexpr std::uint8_t kFlagRoot = 1U << 4U;
constexpr std::uint8_t kFlagReparse = 1U << 5U;

constexpr std::uint64_t kRootFrn = 5;
constexpr std::uint64_t kFrnMask = 0x0000FFFFFFFFFFFFull;
constexpr std::uint16_t kUnknownDepth = 0xFFFF;

constexpr char kCacheMagic[8] = { 'U', 'S', 'I', 'D', 'X', '0', '1', '\0' };
constexpr std::uint32_t kCacheVersion = 1;
constexpr std::uint64_t kMaxEntries = 80'000'000ull;
constexpr std::uint64_t kMaxNameChars = 1ull << 31ull;

std::uint8_t flags_from_attributes(std::uint32_t attributes) {
    std::uint8_t flags = 0;
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        flags |= kFlagFolder;
    }
    if ((attributes & FILE_ATTRIBUTE_HIDDEN) != 0) {
        flags |= kFlagHidden;
    }
    if ((attributes & FILE_ATTRIBUTE_SYSTEM) != 0) {
        flags |= kFlagSystem;
    }
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        flags |= kFlagReparse;
    }
    return flags;
}

std::wstring normalize_root(std::wstring_view root) {
    std::wstring value(root);
    for (wchar_t& character : value) {
        if (character == L'/') {
            character = L'\\';
        }
    }
    if (value.empty()) {
        return value;
    }
    if (value.back() != L'\\') {
        value.push_back(L'\\');
    }
    return value;
}

std::wstring root_name(std::wstring_view root) {
    std::wstring value(root);
    while (value.size() > 1 && value.back() == L'\\') {
        value.pop_back();
    }
    return value;
}

std::wstring volume_root_for_path(std::wstring_view path) {
    if (path.size() >= 3 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/')) {
        std::wstring root(path.substr(0, 3));
        for (wchar_t& character : root) {
            if (character == L'/') {
                character = L'\\';
            }
        }
        return root;
    }
    if (path.size() >= 2 && path[1] == L':' && path.size() == 2) {
        return std::wstring(path) + L"\\";
    }
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        std::size_t slashes = 0;
        std::size_t index = 2;
        for (; index < path.size(); ++index) {
            if (path[index] == L'\\' || path[index] == L'/') {
                ++slashes;
                if (slashes == 2) {
                    break;
                }
            }
        }
        if (index < path.size()) {
            std::wstring root(path.substr(0, index + 1));
            for (wchar_t& character : root) {
                if (character == L'/') {
                    character = L'\\';
                }
            }
            return root;
        }
    }
    return {};
}

bool is_root_name(std::wstring_view name) {
    return (name.size() == 2 && name[1] == L':') || (name.size() > 2 && name[0] == L'\\');
}

void write_bytes(std::ofstream& file, const void* data, std::size_t size) {
    file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
}

template <typename T>
void write_value(std::ofstream& file, const T& value) {
    write_bytes(file, &value, sizeof(T));
}

void write_string(std::ofstream& file, std::wstring_view text) {
    const std::uint32_t length = static_cast<std::uint32_t>(text.size());
    write_value(file, length);
    if (length != 0) {
        write_bytes(file, text.data(), length * sizeof(wchar_t));
    }
}

bool read_bytes(std::ifstream& file, void* data, std::size_t size) {
    file.read(static_cast<char*>(data), static_cast<std::streamsize>(size));
    return file.gcount() == static_cast<std::streamsize>(size);
}

template <typename T>
bool read_value(std::ifstream& file, T& value) {
    return read_bytes(file, &value, sizeof(T));
}

bool read_string(std::ifstream& file, std::wstring& text) {
    std::uint32_t length = 0;
    if (!read_value(file, length)) {
        return false;
    }
    if (length > 1'000'000) {
        return false;
    }
    text.assign(length, L'\0');
    if (length != 0) {
        return read_bytes(file, text.data(), length * sizeof(wchar_t));
    }
    return true;
}

} // namespace

class FileIndex::FrnMap {
public:
    FrnMap() {
        rehash(1024);
    }

    void Reserve(std::size_t expected) {
        std::size_t capacity = 1024;
        while (capacity * 7 / 10 < expected) {
            capacity *= 2;
        }
        if (capacity > keys_.size()) {
            rehash(capacity);
        }
    }

    [[nodiscard]] EntryIndex Find(std::uint64_t key) const {
        if (values_.empty()) {
            return kInvalidEntry;
        }
        std::size_t index = hash(key) & mask_;
        for (;;) {
            if (values_[index] == kInvalidEntry) {
                return kInvalidEntry;
            }
            if (keys_[index] == key) {
                return values_[index];
            }
            index = (index + 1) & mask_;
        }
    }

    void Insert(std::uint64_t key, EntryIndex value) {
        if ((size_ + 1) * 10 >= keys_.size() * 7) {
            rehash(keys_.size() * 2);
        }
        std::size_t index = hash(key) & mask_;
        while (values_[index] != kInvalidEntry) {
            if (keys_[index] == key) {
                values_[index] = value;
                return;
            }
            index = (index + 1) & mask_;
        }
        keys_[index] = key;
        values_[index] = value;
        ++size_;
    }

    void Clear() {
        std::fill(keys_.begin(), keys_.end(), 0);
        std::fill(values_.begin(), values_.end(), kInvalidEntry);
        size_ = 0;
    }

private:
    static std::uint64_t hash(std::uint64_t value) {
        value += 0x9E3779B97F4A7C15ull;
        value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ull;
        value = (value ^ (value >> 27U)) * 0x94D049BB133111EBull;
        return value ^ (value >> 31U);
    }

    void rehash(std::size_t capacity) {
        std::size_t target = 1024;
        while (target < capacity) {
            target *= 2;
        }
        std::vector<std::uint64_t> old_keys = std::move(keys_);
        std::vector<EntryIndex> old_values = std::move(values_);
        keys_.assign(target, 0);
        values_.assign(target, kInvalidEntry);
        mask_ = target - 1;
        size_ = 0;
        for (std::size_t index = 0; index < old_values.size(); ++index) {
            if (old_values[index] != kInvalidEntry) {
                Insert(old_keys[index], old_values[index]);
            }
        }
    }

    std::vector<std::uint64_t> keys_;
    std::vector<EntryIndex> values_;
    std::size_t size_ = 0;
    std::size_t mask_ = 0;
};

FileIndex::FileIndex() : frn_map_(std::make_unique<FrnMap>()) {}

FileIndex::~FileIndex() = default;

std::uint64_t FileIndex::entry_key(std::uint32_t volume, std::uint64_t frn) {
    return (static_cast<std::uint64_t>(volume) << 48U) | (frn & kFrnMask);
}

bool FileIndex::is_root_flag(const Entry& entry) {
    return (entry.flags & kFlagRoot) != 0;
}

bool FileIndex::is_deleted(const Entry& entry) {
    return (entry.flags & kFlagDeleted) != 0;
}

bool FileIndex::is_folder(const Entry& entry) {
    return (entry.flags & kFlagFolder) != 0;
}

void FileIndex::Clear() {
    std::unique_lock lock(mutex_);
    entries_.clear();
    names_.clear();
    volumes_.clear();
    volume_roots_.clear();
    parent_frns_.clear();
    path_map_.clear();
    pending_parents_.clear();
    frn_map_->Clear();
    counts_ = {};
    next_synthetic_frn_ = 1;
    revision_.fetch_add(1, std::memory_order_relaxed);
}

std::uint32_t FileIndex::add_volume_locked(VolumeInfo info) {
    info.root = normalize_root(info.root);
    const std::wstring folded = fold_case(info.root);
    for (std::size_t index = 0; index < volumes_.size(); ++index) {
        if (fold_case(volumes_[index].root) == folded) {
            return static_cast<std::uint32_t>(index);
        }
    }
    if (volumes_.size() >= 255) {
        return kInvalidEntry;
    }
    const std::uint32_t volume = static_cast<std::uint32_t>(volumes_.size());
    info.root = normalize_root(info.root);
    volumes_.push_back(std::move(info));

    Entry root{};
    root.frn = kRootFrn;
    root.parent = kInvalidEntry;
    root.name_offset = static_cast<std::uint32_t>(names_.size());
    const std::wstring name = root_name(volumes_.back().root);
    root.name_length = static_cast<std::uint16_t>(std::min<std::size_t>(name.size(), 0xFFFF));
    root.depth = 0;
    root.flags = kFlagFolder | kFlagRoot;
    root.volume = static_cast<std::uint8_t>(volume);
    names_.insert(names_.end(), name.begin(), name.end());
    const EntryIndex index = static_cast<EntryIndex>(entries_.size());
    entries_.push_back(root);
    volume_roots_.push_back(index);
    parent_frns_.push_back(0);
    frn_map_->Insert(entry_key(volume, kRootFrn), index);
    counts_.roots += 1;
    revision_.fetch_add(1, std::memory_order_relaxed);
    return volume;
}

std::uint32_t FileIndex::AddVolume(VolumeInfo info) {
    std::unique_lock lock(mutex_);
    return add_volume_locked(std::move(info));
}

std::uint32_t FileIndex::append_entry_locked(std::uint32_t volume, std::uint64_t frn,
                                             std::uint64_t parent_frn, std::wstring_view name,
                                             std::uint8_t flags, bool track_parent) {
    Entry entry{};
    entry.frn = frn;
    entry.parent = kInvalidEntry;
    entry.name_offset = static_cast<std::uint32_t>(names_.size());
    entry.name_length = static_cast<std::uint16_t>(std::min<std::size_t>(name.size(), 0xFFFF));
    entry.depth = 0;
    entry.flags = flags;
    entry.volume = static_cast<std::uint8_t>(volume);
    names_.insert(names_.end(), name.begin(), name.begin() + entry.name_length);
    const EntryIndex index = static_cast<EntryIndex>(entries_.size());
    entries_.push_back(entry);
    parent_frns_.push_back(track_parent ? parent_frn : 0);
    frn_map_->Insert(entry_key(volume, frn), index);
    update_counts_for(entry, 1);
    revision_.fetch_add(1, std::memory_order_relaxed);
    return index;
}

void FileIndex::update_counts_for(const Entry& entry, int delta) {
    if (is_root_flag(entry)) {
        counts_.roots = static_cast<std::uint64_t>(
            std::max<std::int64_t>(0, static_cast<std::int64_t>(counts_.roots) + delta));
    } else if (is_folder(entry)) {
        counts_.folders = static_cast<std::uint64_t>(
            std::max<std::int64_t>(0, static_cast<std::int64_t>(counts_.folders) + delta));
    } else {
        counts_.files = static_cast<std::uint64_t>(
            std::max<std::int64_t>(0, static_cast<std::int64_t>(counts_.files) + delta));
    }
    if ((entry.flags & kFlagHidden) != 0) {
        counts_.hidden = static_cast<std::uint64_t>(
            std::max<std::int64_t>(0, static_cast<std::int64_t>(counts_.hidden) + delta));
    }
    if ((entry.flags & kFlagSystem) != 0) {
        counts_.system = static_cast<std::uint64_t>(
            std::max<std::int64_t>(0, static_cast<std::int64_t>(counts_.system) + delta));
    }
}

bool FileIndex::AddRecord(std::uint32_t volume, std::uint64_t frn, std::uint64_t parent_frn,
                          std::wstring_view name, std::uint32_t attributes) {
    if (name.empty() || name == L"." || name == L"..") {
        return false;
    }
    std::unique_lock lock(mutex_);
    if (volume >= volumes_.size()) {
        return false;
    }
    if (frn == kRootFrn) {
        return true;
    }
    const std::uint8_t flags = flags_from_attributes(attributes);
    const std::uint64_t key = entry_key(volume, frn);
    const EntryIndex existing = frn_map_->Find(key);
    if (existing != kInvalidEntry) {
        Entry& entry = entries_[existing];
        if (is_deleted(entry)) {
            entry.flags &= static_cast<std::uint8_t>(~kFlagDeleted);
            update_counts_for(entry, 1);
        }
        const std::uint8_t old_flags = entry.flags;
        if ((old_flags & kFlagFolder) != (flags & kFlagFolder)) {
            if ((old_flags & kFlagFolder) != 0) {
                counts_.folders = counts_.folders > 0 ? counts_.folders - 1 : 0;
                counts_.files += 1;
            } else {
                counts_.files = counts_.files > 0 ? counts_.files - 1 : 0;
                counts_.folders += 1;
            }
        }
        if ((old_flags & kFlagHidden) != (flags & kFlagHidden)) {
            const std::int64_t next = static_cast<std::int64_t>(counts_.hidden) +
                                      ((flags & kFlagHidden) != 0 ? 1 : -1);
            counts_.hidden = static_cast<std::uint64_t>(std::max<std::int64_t>(0, next));
        }
        if ((old_flags & kFlagSystem) != (flags & kFlagSystem)) {
            const std::int64_t next = static_cast<std::int64_t>(counts_.system) +
                                      ((flags & kFlagSystem) != 0 ? 1 : -1);
            counts_.system = static_cast<std::uint64_t>(std::max<std::int64_t>(0, next));
        }
        entry.flags = flags;
        entry.name_offset = static_cast<std::uint32_t>(names_.size());
        entry.name_length = static_cast<std::uint16_t>(std::min<std::size_t>(name.size(), 0xFFFF));
        names_.insert(names_.end(), name.begin(), name.begin() + entry.name_length);
        if (!parent_frns_.empty()) {
            parent_frns_[existing] = parent_frn;
        }
        const EntryIndex parent = frn_map_->Find(entry_key(volume, parent_frn));
        if (parent != kInvalidEntry && parent != existing) {
            entry.parent = parent;
            entry.depth = static_cast<std::uint16_t>(
                std::min<unsigned>(entries_[parent].depth + 1U, kUnknownDepth - 1U));
            pending_parents_.erase(existing);
        } else {
            pending_parents_[existing] = parent_frn;
        }
        revision_.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    const EntryIndex index =
        append_entry_locked(volume, frn, parent_frn, name, flags, true);
    const EntryIndex parent = frn_map_->Find(entry_key(volume, parent_frn));
    if (parent != kInvalidEntry) {
        entries_[index].parent = parent;
        parent_frns_[index] = 0;
    }
    return true;
}

void FileIndex::AddPath(std::wstring_view full_path, bool directory, std::uint32_t attributes) {
    if (full_path.empty()) {
        return;
    }
    std::wstring path(full_path);
    for (wchar_t& character : path) {
        if (character == L'/') {
            character = L'\\';
        }
    }
    while (path.size() > 1 && path.back() == L'\\') {
        path.pop_back();
    }
    const std::wstring root = volume_root_for_path(path);
    if (root.empty()) {
        return;
    }

    std::unique_lock lock(mutex_);
    std::uint32_t volume = kInvalidEntry;
    const std::wstring folded_root = fold_case(root);
    for (std::size_t index = 0; index < volumes_.size(); ++index) {
        if (fold_case(volumes_[index].root) == folded_root) {
            volume = static_cast<std::uint32_t>(index);
            break;
        }
    }
    if (volume == kInvalidEntry) {
        VolumeInfo info;
        info.root = root;
        info.device = root;
        info.label = L"";
        info.ntfs = false;
        volume = add_volume_locked(std::move(info));
    }
    if (volume == kInvalidEntry) {
        return;
    }

    const std::wstring relative = path.size() > root.size() ? path.substr(root.size()) : L"";
    EntryIndex parent = volume < volume_roots_.size() ? volume_roots_[volume] : kInvalidEntry;
    if (parent == kInvalidEntry) {
        return;
    }

    std::wstring current = root;
    std::size_t start = 0;
    while (start <= relative.size()) {
        const std::size_t slash = relative.find(L'\\', start);
        const std::size_t end = slash == std::wstring::npos ? relative.size() : slash;
        const std::wstring_view segment = std::wstring_view(relative).substr(start, end - start);
        if (!segment.empty() && segment != L"." && segment != L"..") {
            if (!current.empty() && current.back() != L'\\') {
                current.push_back(L'\\');
            }
            current.append(segment);
            const bool last = slash == std::wstring::npos;
            const bool is_dir = !last || directory;
            const std::wstring folded = fold_case(current);
            const auto found = path_map_.find(folded);
            if (found != path_map_.end()) {
                parent = found->second;
            } else {
                std::uint64_t synthetic = next_synthetic_frn_++;
                if (synthetic == kRootFrn) {
                    synthetic = next_synthetic_frn_++;
                }
                std::uint8_t flags = is_dir ? kFlagFolder : 0;
                flags |= flags_from_attributes(attributes) & (kFlagHidden | kFlagSystem | kFlagReparse);
                const EntryIndex created =
                    append_entry_locked(volume, synthetic, 0, segment, flags, false);
                entries_[created].parent = parent;
                entries_[created].depth = static_cast<std::uint16_t>(
                    std::min<unsigned>(entries_[parent].depth + 1U, kUnknownDepth - 1U));
                path_map_.emplace(folded, created);
                parent = created;
            }
        }
        if (slash == std::wstring::npos) {
            break;
        }
        start = slash + 1;
    }
    revision_.fetch_add(1, std::memory_order_relaxed);
}

void FileIndex::Finalize() {
    std::unique_lock lock(mutex_);
    resolve_parents_locked();
    assign_depths_locked();
    parent_frns_.clear();
    parent_frns_.shrink_to_fit();
    pending_parents_.clear();
    revision_.fetch_add(1, std::memory_order_relaxed);
}

void FileIndex::FinalizePaths() {
    std::unique_lock lock(mutex_);
    path_map_.clear();
    std::unordered_map<std::wstring, EntryIndex>().swap(path_map_);
    revision_.fetch_add(1, std::memory_order_relaxed);
}

void FileIndex::resolve_parents_locked() {
    if (parent_frns_.size() == entries_.size()) {
        for (std::size_t index = 0; index < entries_.size(); ++index) {
            Entry& entry = entries_[index];
            if (is_root_flag(entry) || entry.parent != kInvalidEntry) {
                continue;
            }
            const std::uint64_t parent_frn = parent_frns_[index];
            if (parent_frn == 0) {
                continue;
            }
            const EntryIndex parent = frn_map_->Find(entry_key(entry.volume, parent_frn));
            if (parent != kInvalidEntry && parent != index) {
                entry.parent = parent;
            }
        }
    }
    for (auto it = pending_parents_.begin(); it != pending_parents_.end();) {
        Entry& entry = entries_[it->first];
        const EntryIndex parent = frn_map_->Find(entry_key(entry.volume, it->second));
        if (parent != kInvalidEntry && parent != it->first) {
            entry.parent = parent;
            it = pending_parents_.erase(it);
        } else {
            ++it;
        }
    }
}

void FileIndex::assign_depths_locked() {
    for (Entry& entry : entries_) {
        entry.depth = is_root_flag(entry) ? 0 : kUnknownDepth;
    }
    std::vector<EntryIndex> chain;
    chain.reserve(256);
    for (std::size_t index = 0; index < entries_.size(); ++index) {
        if (entries_[index].depth != kUnknownDepth) {
            continue;
        }
        chain.clear();
        EntryIndex cursor = static_cast<EntryIndex>(index);
        unsigned steps = 0;
        while (cursor != kInvalidEntry && entries_[cursor].depth == kUnknownDepth &&
               steps < 256) {
            chain.push_back(cursor);
            cursor = entries_[cursor].parent;
            ++steps;
        }
        std::uint16_t depth = 1;
        if (cursor != kInvalidEntry && entries_[cursor].depth != kUnknownDepth) {
            depth = static_cast<std::uint16_t>(
                std::min<unsigned>(entries_[cursor].depth + 1U, kUnknownDepth - 1U));
        }
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            if (depth == kUnknownDepth) {
                break;
            }
            entries_[*it].depth = depth;
            depth = static_cast<std::uint16_t>(
                std::min<unsigned>(depth + 1U, kUnknownDepth - 1U));
        }
    }
}

bool FileIndex::RemoveRecord(std::uint32_t volume, std::uint64_t frn) {
    std::unique_lock lock(mutex_);
    if (volume >= volumes_.size()) {
        return false;
    }
    const EntryIndex index = frn_map_->Find(entry_key(volume, frn));
    if (index == kInvalidEntry) {
        return false;
    }
    Entry& entry = entries_[index];
    if (is_deleted(entry)) {
        return true;
    }
    update_counts_for(entry, -1);
    entry.flags |= kFlagDeleted;
    revision_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void FileIndex::ResolvePending() {
    std::unique_lock lock(mutex_);
    for (auto it = pending_parents_.begin(); it != pending_parents_.end();) {
        Entry& entry = entries_[it->first];
        const EntryIndex parent = frn_map_->Find(entry_key(entry.volume, it->second));
        if (parent != kInvalidEntry && parent != it->first) {
            entry.parent = parent;
            entry.depth = static_cast<std::uint16_t>(
                std::min<unsigned>(entries_[parent].depth + 1U, kUnknownDepth - 1U));
            it = pending_parents_.erase(it);
        } else {
            ++it;
        }
    }
}

void FileIndex::SetVolumeJournal(std::uint32_t volume, std::uint64_t journal_id,
                                 std::uint64_t cached_usn, std::uint64_t next_usn,
                                 std::uint64_t first_usn) {
    std::unique_lock lock(mutex_);
    if (volume >= volumes_.size()) {
        return;
    }
    volumes_[volume].journal_id = journal_id;
    volumes_[volume].cached_usn = cached_usn;
    volumes_[volume].next_usn = next_usn;
    volumes_[volume].first_usn = first_usn;
}

std::uint64_t FileIndex::revision() const noexcept {
    return revision_.load(std::memory_order_relaxed);
}

EntryCounts FileIndex::counts() const {
    std::shared_lock lock(mutex_);
    return counts_;
}

std::vector<VolumeInfo> FileIndex::volumes() const {
    std::shared_lock lock(mutex_);
    return volumes_;
}

std::size_t FileIndex::entry_count() const {
    std::shared_lock lock(mutex_);
    return entries_.size();
}

std::wstring_view FileIndex::name_view(const Entry& entry) const {
    if (entry.name_offset > names_.size() ||
        static_cast<std::size_t>(entry.name_offset) + entry.name_length > names_.size()) {
        return {};
    }
    return std::wstring_view(names_.data() + entry.name_offset, entry.name_length);
}

std::wstring FileIndex::build_path_locked(EntryIndex entry_index) const {
    if (entry_index >= entries_.size()) {
        return {};
    }
    std::array<std::wstring_view, 256> parts{};
    std::size_t count = 0;
    EntryIndex cursor = entry_index;
    unsigned steps = 0;
    while (cursor != kInvalidEntry && cursor < entries_.size() && count < parts.size() &&
           steps < 256) {
        const Entry& entry = entries_[cursor];
        parts[count++] = name_view(entry);
        if (is_root_flag(entry)) {
            break;
        }
        cursor = entry.parent;
        ++steps;
    }
    if (count == 0) {
        return {};
    }
    std::size_t size = 0;
    for (std::size_t index = 0; index < count; ++index) {
        size += parts[index].size() + (index + 1 < count ? 1 : 0);
    }
    std::wstring path;
    path.reserve(size);
    for (std::size_t index = count; index > 0; --index) {
        path.append(parts[index - 1]);
        if (index > 1) {
            path.push_back(L'\\');
        }
    }
    return path;
}

std::wstring FileIndex::build_location_locked(EntryIndex entry_index) const {
    if (entry_index >= entries_.size()) {
        return {};
    }
    const Entry& entry = entries_[entry_index];
    if (entry.parent == kInvalidEntry) {
        if (entry.volume < volumes_.size()) {
            return volumes_[entry.volume].root;
        }
        return {};
    }
    if (entry.parent >= entries_.size()) {
        return {};
    }
    const Entry& parent = entries_[entry.parent];
    if (is_root_flag(parent) && parent.volume < volumes_.size()) {
        return volumes_[parent.volume].root;
    }
    return build_path_locked(entry.parent);
}

bool FileIndex::matches_paths_locked(const Entry& entry, const Query& query) const {
    if (query.paths.empty() && query.excluded_paths.empty()) {
        return true;
    }
    constexpr std::size_t kBitLimit = 64;
    std::uint64_t matched = 0;
    const std::uint64_t needed =
        query.paths.size() >= kBitLimit ? 0 : ((1ull << query.paths.size()) - 1ull);
    EntryIndex cursor = entry.parent;
    unsigned steps = 0;
    while (cursor != kInvalidEntry && cursor < entries_.size() && steps < 256) {
        const Entry& ancestor = entries_[cursor];
        const std::wstring_view name = name_view(ancestor);
        for (std::size_t index = 0; index < query.excluded_paths.size(); ++index) {
            if (contains_folded(name, query.excluded_paths[index])) {
                return false;
            }
        }
        if (query.paths.size() < kBitLimit) {
            for (std::size_t index = 0; index < query.paths.size(); ++index) {
                if ((matched & (1ull << index)) == 0 &&
                    contains_folded(name, query.paths[index])) {
                    matched |= (1ull << index);
                }
            }
        }
        if (is_root_flag(ancestor)) {
            break;
        }
        cursor = ancestor.parent;
        ++steps;
    }
    if (!query.paths.empty()) {
        if (query.paths.size() >= kBitLimit) {
            for (const std::wstring& wanted : query.paths) {
                bool found = false;
                EntryIndex scan = entry.parent;
                unsigned inner = 0;
                while (scan != kInvalidEntry && scan < entries_.size() && inner < 256) {
                    if (contains_folded(name_view(entries_[scan]), wanted)) {
                        found = true;
                        break;
                    }
                    if (is_root_flag(entries_[scan])) {
                        break;
                    }
                    scan = entries_[scan].parent;
                    ++inner;
                }
                if (!found) {
                    return false;
                }
            }
        } else {
            return matched == needed;
        }
    }
    return true;
}

SearchResults FileIndex::Search(const Query& query, Filter filter, SortMode sort,
                                std::size_t limit, bool show_hidden,
                                std::uint64_t generation,
                                const ExclusionRules& exclusions) const {
    const auto started = std::chrono::steady_clock::now();
    SearchResults results;
    results.generation = generation;
    results.query = query.raw;
    results.filter = filter;
    if (filter == Filter::Apps || query.apps_only) {
        return results;
    }
    if (limit == 0) {
        limit = 200;
    }

    std::shared_lock lock(mutex_);
    results.scanned = entries_.size();
    if (entries_.empty() || (query.empty() && filter == Filter::All)) {
        return results;
    }

    const bool want_folders = query.folders_only || (!query.files_only && filter == Filter::Folders);
    const bool want_files = query.files_only || (!query.folders_only && filter == Filter::Files);
    std::vector<std::wstring> folded_roots;
    folded_roots.reserve(volumes_.size());
    for (const VolumeInfo& volume : volumes_) {
        folded_roots.push_back(fold_case(volume.root));
    }

    struct Candidate {
        int score = 0;
        EntryIndex index = kInvalidEntry;
    };
    const auto worse = [](const Candidate& left, const Candidate& right) {
        if (left.score != right.score) {
            return left.score > right.score;
        }
        return left.index > right.index;
    };
    using Heap = std::priority_queue<Candidate, std::vector<Candidate>, decltype(worse)>;

    std::mutex merge_mutex;
    Heap top(worse);
    std::atomic<std::uint64_t> total{ 0 };

    const auto push_candidate = [&](Heap& heap, const Candidate& candidate) {
        if (heap.size() < limit) {
            heap.push(candidate);
        } else if (candidate.score > heap.top().score ||
                   (candidate.score == heap.top().score && candidate.index < heap.top().index)) {
            heap.pop();
            heap.push(candidate);
        }
    };

    const std::uint64_t entry_count = entries_.size();
    pool_.ParallelFor(static_cast<std::size_t>(entry_count),
                      [&](std::size_t begin, std::size_t end) {
                          Heap local(worse);
                          std::uint64_t local_matches = 0;
                          for (std::size_t index = begin; index < end; ++index) {
                              const Entry& entry = entries_[index];
                              if (is_deleted(entry) || is_root_flag(entry)) {
                                  continue;
                              }
                              const bool folder = is_folder(entry);
                              if ((want_folders && !folder) || (want_files && folder)) {
                                  continue;
                              }
                              if (!show_hidden &&
                                  ((entry.flags & (kFlagHidden | kFlagSystem)) != 0)) {
                                  continue;
                              }
                              if (!query.drives.empty()) {
                                  const std::wstring& root = folded_roots[entry.volume];
                                  bool matched_drive = false;
                                  for (const std::wstring& drive : query.drives) {
                                      if (root.rfind(drive, 0) == 0) {
                                          matched_drive = true;
                                          break;
                                      }
                                  }
                                  if (!matched_drive) {
                                      continue;
                                  }
                              }
                              if (!matches_paths_locked(entry, query)) {
                                  continue;
                              }
                              const std::wstring_view name = name_view(entry);
                              int score = 0;
                              if (!name_matches(name, query, &score)) {
                                  continue;
                              }
                              if (!exclusions.empty()) {
                                  bool excluded = false;
                                  if (exclusions.hidden || exclusions.system ||
                                      !exclusions.patterns.empty()) {
                                      EntryIndex cursor = static_cast<EntryIndex>(index);
                                      unsigned steps = 0;
                                      while (cursor != kInvalidEntry && cursor < entries_.size() &&
                                             steps < 256) {
                                          const Entry& current = entries_[cursor];
                                          if (!is_root_flag(current) &&
                                              ((exclusions.hidden &&
                                                (current.flags & kFlagHidden) != 0) ||
                                               (exclusions.system &&
                                                (current.flags & kFlagSystem) != 0) ||
                                               name_is_excluded(name_view(current), exclusions))) {
                                              excluded = true;
                                              break;
                                          }
                                          if (is_root_flag(current)) {
                                              break;
                                          }
                                          cursor = current.parent;
                                          ++steps;
                                      }
                                  }
                                  if (!excluded && !exclusions.folders.empty()) {
                                      excluded = path_is_excluded(
                                          build_path_locked(static_cast<EntryIndex>(index)),
                                          exclusions);
                                  }
                                  if (excluded) {
                                      continue;
                                  }
                              }
                              score -= static_cast<int>(std::min<unsigned>(entry.depth, 20));
                              if (folder) {
                                  score += 3;
                              }
                              if (score < 0) {
                                  score = 0;
                              }
                              ++local_matches;
                              push_candidate(local, Candidate{ score, static_cast<EntryIndex>(index) });
                          }
                          total.fetch_add(local_matches, std::memory_order_relaxed);
                          if (!local.empty()) {
                              std::lock_guard merge(merge_mutex);
                              while (!local.empty()) {
                                  push_candidate(top, local.top());
                                  local.pop();
                              }
                          }
                      });

    std::vector<Candidate> candidates;
    candidates.reserve(top.size());
    while (!top.empty()) {
        candidates.push_back(top.top());
        top.pop();
    }
    if (sort == SortMode::Name) {
        std::sort(candidates.begin(), candidates.end(), [&](const Candidate& left,
                                                            const Candidate& right) {
            const std::wstring left_name = fold_case(name_view(entries_[left.index]));
            const std::wstring right_name = fold_case(name_view(entries_[right.index]));
            if (left_name != right_name) {
                return left_name < right_name;
            }
            return left.index < right.index;
        });
    } else if (sort == SortMode::Kind) {
        std::sort(candidates.begin(), candidates.end(), [&](const Candidate& left,
                                                            const Candidate& right) {
            const bool left_folder = is_folder(entries_[left.index]);
            const bool right_folder = is_folder(entries_[right.index]);
            if (left_folder != right_folder) {
                return left_folder > right_folder;
            }
            const std::wstring left_name = fold_case(name_view(entries_[left.index]));
            const std::wstring right_name = fold_case(name_view(entries_[right.index]));
            if (left_name != right_name) {
                return left_name < right_name;
            }
            return left.index < right.index;
        });
    } else {
        std::sort(candidates.begin(), candidates.end(), [&](const Candidate& left,
                                                            const Candidate& right) {
            if (left.score != right.score) {
                return left.score > right.score;
            }
            const std::wstring_view left_name = name_view(entries_[left.index]);
            const std::wstring_view right_name = name_view(entries_[right.index]);
            if (left_name.size() != right_name.size()) {
                return left_name.size() < right_name.size();
            }
            return left.index < right.index;
        });
    }

    results.items.reserve(candidates.size());
    for (const Candidate& candidate : candidates) {
        const Entry& entry = entries_[candidate.index];
        SearchResultItem item;
        item.entry = candidate.index;
        item.name = std::wstring(name_view(entry));
        item.path = build_path_locked(candidate.index);
        item.location = build_location_locked(candidate.index);
        item.folder = is_folder(entry);
        item.score = candidate.score;
        results.items.push_back(std::move(item));
    }
    results.total_matches = total.load(std::memory_order_relaxed);
    results.truncated = results.total_matches > results.items.size();
    results.elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    return results;
}

bool FileIndex::info_of(EntryIndex entry_index, EntryView& view) const {
    std::shared_lock lock(mutex_);
    if (entry_index >= entries_.size()) {
        return false;
    }
    const Entry& entry = entries_[entry_index];
    if (is_deleted(entry)) {
        return false;
    }
    view.name = std::wstring(name_view(entry));
    view.path = build_path_locked(entry_index);
    view.location = build_location_locked(entry_index);
    view.volume_root = entry.volume < volumes_.size() ? volumes_[entry.volume].root : L"";
    view.folder = is_folder(entry);
    view.hidden = (entry.flags & kFlagHidden) != 0;
    view.system = (entry.flags & kFlagSystem) != 0;
    view.root = is_root_flag(entry);
    view.depth = entry.depth;
    return true;
}

std::wstring FileIndex::path_of(EntryIndex entry) const {
    std::shared_lock lock(mutex_);
    return build_path_locked(entry);
}

std::wstring FileIndex::name_of(EntryIndex entry) const {
    std::shared_lock lock(mutex_);
    if (entry >= entries_.size()) {
        return {};
    }
    return std::wstring(name_view(entries_[entry]));
}

bool FileIndex::Save(const std::wstring& path) const {
    std::shared_lock lock(mutex_);
    if (entries_.size() > kMaxEntries || names_.size() > kMaxNameChars) {
        return false;
    }
    const std::wstring temporary = path + L".tmp";
    std::ofstream file(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    if (!file) {
        return false;
    }
    write_bytes(file, kCacheMagic, sizeof(kCacheMagic));
    write_value(file, kCacheVersion);
    const std::uint32_t volume_count = static_cast<std::uint32_t>(volumes_.size());
    const std::uint64_t entry_count = entries_.size();
    const std::uint64_t name_chars = names_.size();
    write_value(file, volume_count);
    write_value(file, entry_count);
    write_value(file, name_chars);
    for (const VolumeInfo& volume : volumes_) {
        write_string(file, volume.device);
        write_string(file, volume.root);
        write_string(file, volume.label);
        write_value(file, volume.serial);
        write_value(file, volume.journal_id);
        write_value(file, volume.cached_usn);
        write_value(file, volume.next_usn);
        write_value(file, volume.first_usn);
        write_value(file, volume.entries);
        const std::uint8_t ntfs = volume.ntfs ? 1 : 0;
        write_value(file, ntfs);
    }
    if (!entries_.empty()) {
        write_bytes(file, entries_.data(), entries_.size() * sizeof(Entry));
    }
    if (!names_.empty()) {
        write_bytes(file, names_.data(), names_.size() * sizeof(wchar_t));
    }
    file.flush();
    if (!file) {
        return false;
    }
    file.close();
    if (MoveFileExW(temporary.c_str(), path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE) {
        DeleteFileW(temporary.c_str());
        return false;
    }
    return true;
}

bool FileIndex::Load(const std::wstring& path) {
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file) {
        return false;
    }
    char magic[sizeof(kCacheMagic)]{};
    if (!read_bytes(file, magic, sizeof(magic)) || std::memcmp(magic, kCacheMagic, sizeof(magic)) != 0) {
        return false;
    }
    std::uint32_t version = 0;
    std::uint32_t volume_count = 0;
    std::uint64_t entry_count = 0;
    std::uint64_t name_chars = 0;
    if (!read_value(file, version) || version != kCacheVersion ||
        !read_value(file, volume_count) || volume_count > 255 ||
        !read_value(file, entry_count) || entry_count > kMaxEntries ||
        !read_value(file, name_chars) || name_chars > kMaxNameChars) {
        return false;
    }

    std::vector<VolumeInfo> volumes;
    volumes.reserve(volume_count);
    for (std::uint32_t index = 0; index < volume_count; ++index) {
        VolumeInfo volume;
        std::uint8_t ntfs = 0;
        if (!read_string(file, volume.device) || !read_string(file, volume.root) ||
            !read_string(file, volume.label) || !read_value(file, volume.serial) ||
            !read_value(file, volume.journal_id) || !read_value(file, volume.cached_usn) ||
            !read_value(file, volume.next_usn) || !read_value(file, volume.first_usn) ||
            !read_value(file, volume.entries) || !read_value(file, ntfs)) {
            return false;
        }
        volume.ntfs = ntfs != 0;
        volumes.push_back(std::move(volume));
    }

    std::vector<Entry> entries;
    entries.resize(static_cast<std::size_t>(entry_count));
    if (entry_count != 0 &&
        !read_bytes(file, entries.data(), entries.size() * sizeof(Entry))) {
        return false;
    }
    std::vector<wchar_t> names;
    names.resize(static_cast<std::size_t>(name_chars));
    if (name_chars != 0 && !read_bytes(file, names.data(), names.size() * sizeof(wchar_t))) {
        return false;
    }
    for (const Entry& entry : entries) {
        if (entry.volume >= volumes.size() ||
            (entry.parent != kInvalidEntry && entry.parent >= entries.size()) ||
            static_cast<std::size_t>(entry.name_offset) + entry.name_length > names.size()) {
            return false;
        }
    }

    auto map = std::make_unique<FrnMap>();
    map->Reserve(entries.size());
    EntryCounts counts;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const Entry& entry = entries[index];
        map->Insert(entry_key(entry.volume, entry.frn), static_cast<EntryIndex>(index));
        if ((entry.flags & kFlagDeleted) != 0) {
            continue;
        }
        if ((entry.flags & kFlagRoot) != 0) {
            counts.roots += 1;
        } else if ((entry.flags & kFlagFolder) != 0) {
            counts.folders += 1;
        } else {
            counts.files += 1;
        }
        if ((entry.flags & kFlagHidden) != 0) {
            counts.hidden += 1;
        }
        if ((entry.flags & kFlagSystem) != 0) {
            counts.system += 1;
        }
    }

    std::unique_lock lock(mutex_);
    entries_ = std::move(entries);
    names_ = std::move(names);
    volumes_ = std::move(volumes);
    volume_roots_.clear();
    volume_roots_.reserve(volumes_.size());
    for (std::size_t index = 0; index < entries_.size(); ++index) {
        const Entry& entry = entries_[index];
        if ((entry.flags & kFlagRoot) != 0) {
            if (entry.volume < volumes_.size()) {
                if (volume_roots_.size() <= entry.volume) {
                    volume_roots_.resize(entry.volume + 1, kInvalidEntry);
                }
                volume_roots_[entry.volume] = static_cast<EntryIndex>(index);
            }
        }
    }
    frn_map_ = std::move(map);
    parent_frns_.clear();
    path_map_.clear();
    pending_parents_.clear();
    counts_ = counts;
    next_synthetic_frn_ = 1;
    revision_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

} // namespace uf::core::search
