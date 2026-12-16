#include "core/search/indexer.h"

#include "core/search/exclusions.h"
#include "core/search/folder_index.h"
#include "core/search/mft.h"
#include "core/search/query.h"
#include "core/text/localization.h"
#include "core/text/utf8.h"
#include "platform/windows/app_runtime.h"
#include "platform/windows/win32_error.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace uf::core::search {
namespace {

constexpr std::chrono::milliseconds kJournalPoll{ 350 };

std::wstring known_folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path)) && path != nullptr) {
        std::wstring result(path);
        CoTaskMemFree(path);
        return result;
    }
    return {};
}

std::wstring folded_root(std::wstring_view root) {
    return fold_case(root);
}

bool volume_matches(const VolumeInfo& left, const VolumeInfo& right) {
    return folded_root(left.root) == folded_root(right.root);
}

std::string read_text_file(const std::wstring& path) {
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file) {
        return {};
    }
    std::ostringstream contents;
    contents << file.rdbuf();
    return contents.str();
}

void write_text_file(const std::wstring& path, std::string_view text) {
    const std::wstring temporary = path + L".tmp";
    std::ofstream file(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    if (!file) {
        return;
    }
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file) {
        file.close();
        DeleteFileW(temporary.c_str());
        return;
    }
    file.close();
    if (MoveFileExW(temporary.c_str(), path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE) {
        DeleteFileW(temporary.c_str());
    }
}

} // namespace

Indexer::Indexer(std::wstring cache_path) : cache_path_(std::move(cache_path)) {
    folder_cache_path_ = cache_path_ + L".folders";
    status_.elevated = platform::is_elevated();
    status_.phase = IndexProgress::Phase::Idle;
    status_.source = IndexSource::None;
}

Indexer::~Indexer() {
    Stop(false);
}

void Indexer::Start(const Settings& settings) {
    std::lock_guard lock(mutex_);
    if (started_) {
        return;
    }
    settings_ = settings;
    stopping_ = false;
    reindex_ = false;
    started_ = true;
    build_started_ = std::chrono::steady_clock::now();
    worker_ = std::thread([this] { Loop(); });
}

void Indexer::Reindex(const Settings& settings) {
    std::lock_guard lock(mutex_);
    settings_ = settings;
    reindex_ = true;
    force_rebuild_ = true;
    wake_.notify_all();
}

void Indexer::Stop(bool save_cache) {
    std::thread worker;
    IndexSource source = IndexSource::None;
    IndexProgress::Phase phase = IndexProgress::Phase::Idle;
    {
        std::lock_guard lock(mutex_);
        if (!started_) {
            return;
        }
        stopping_ = true;
        wake_.notify_all();
        worker = std::move(worker_);
        started_ = false;
        source = status_.source;
        phase = status_.phase;
    }
    if (worker.joinable()) {
        worker.join();
    }
    if (save_cache && !cache_path_.empty() && phase == IndexProgress::Phase::Ready) {
        if (source == IndexSource::Mft) {
            index_.Save(cache_path_);
        } else if (source == IndexSource::Folders && !folder_cache_path_.empty()) {
            index_.Save(folder_cache_path_);
        }
    }
}

IndexProgress Indexer::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

bool Indexer::ready() const {
    std::lock_guard lock(mutex_);
    return status_.phase == IndexProgress::Phase::Ready;
}

std::uint64_t Indexer::revision() const {
    return index_.revision();
}

FileIndex& Indexer::index() noexcept {
    return index_;
}

const FileIndex& Indexer::index() const noexcept {
    return index_;
}

AppIndex& Indexer::apps() noexcept {
    return apps_;
}

const AppIndex& Indexer::apps() const noexcept {
    return apps_;
}

bool Indexer::stop_requested() const {
    std::lock_guard lock(mutex_);
    return stopping_;
}

bool Indexer::reindex_requested() const {
    std::lock_guard lock(mutex_);
    return reindex_;
}

void Indexer::wait_for(std::chrono::milliseconds duration) {
    std::unique_lock lock(mutex_);
    wake_.wait_for(lock, duration, [this] { return stopping_ || reindex_; });
}

void Indexer::sleep_while_ready() {
    std::unique_lock lock(mutex_);
    wake_.wait(lock, [this] { return stopping_ || reindex_; });
}

void Indexer::set_phase(IndexProgress::Phase phase, IndexSource source) {
    std::lock_guard lock(mutex_);
    status_.phase = phase;
    status_.source = source;
    status_.can_reindex = phase == IndexProgress::Phase::Ready ||
                          phase == IndexProgress::Phase::Error ||
                          phase == IndexProgress::Phase::WaitingForElevation;
    status_.elevated = platform::is_elevated();
}

void Indexer::set_counts() {
    const EntryCounts counts = index_.counts();
    const std::size_t app_count = apps_.size();
    const std::size_t volume_count = index_.volumes().size();
    std::lock_guard lock(mutex_);
    status_.files = counts.files;
    status_.folders = counts.folders;
    status_.apps = app_count;
    status_.volumes = volume_count;
}

void Indexer::publish(IndexProgress progress) {
    std::lock_guard lock(mutex_);
    status_ = std::move(progress);
}

void Indexer::Loop() {
    for (;;) {
        {
            std::unique_lock lock(mutex_);
            if (stopping_) {
                return;
            }
            reindex_ = false;
            build_started_ = std::chrono::steady_clock::now();
        }

        Build();
        if (stop_requested()) {
            return;
        }

        IndexProgress current = status();
        if (reindex_requested()) {
            continue;
        }

        if (current.source == IndexSource::Mft && current.phase == IndexProgress::Phase::Ready) {
            while (!stop_requested() && !reindex_requested()) {
                wait_for(kJournalPoll);
                if (stop_requested()) {
                    return;
                }
                if (reindex_requested()) {
                    break;
                }
                bool changed = false;
                bool rebuild = false;
                const std::vector<VolumeInfo> volumes = index_.volumes();
                for (const VolumeInfo& volume : volumes) {
                    std::uint32_t volume_id = 0;
                    bool found = false;
                    const std::vector<VolumeInfo> all = index_.volumes();
                    for (std::size_t index = 0; index < all.size(); ++index) {
                        if (volume_matches(all[index], volume)) {
                            volume_id = static_cast<std::uint32_t>(index);
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        continue;
                    }
                    const CatchUpResult result =
                        catch_up(index_, volume_id, volume, volume.next_usn,
                                 [this] { return stop_requested(); });
                    if (result.needs_rebuild) {
                        rebuild = true;
                        break;
                    }
                    if (!result.ok) {
                        if (result.access_denied) {
                            std::lock_guard lock(mutex_);
                            status_.detail = core::tr(L"Administrator access required");
                        }
                        continue;
                    }
                    index_.SetVolumeJournal(volume_id, result.journal_id, result.next_usn,
                                            result.next_usn, volume.first_usn);
                    if (result.applied > 0) {
                        changed = true;
                    }
                }
                if (rebuild) {
                    std::lock_guard lock(mutex_);
                    reindex_ = true;
                    wake_.notify_all();
                    break;
                }
                if (changed) {
                    set_counts();
                }
            }
            continue;
        }

        sleep_while_ready();
    }
}

void Indexer::Build() {
    const Settings settings = [this] {
        std::lock_guard lock(mutex_);
        return settings_;
    }();
    const bool elevated = platform::is_elevated();
    {
        std::lock_guard lock(mutex_);
        status_.elevated = elevated;
    }

    const bool wants_folders = settings.index_mode == IndexMode::Folders ||
                               (settings.index_mode == IndexMode::Auto && !elevated);
    if (wants_folders) {
        BuildFolders();
        return;
    }
    if (!elevated) {
        IndexProgress waiting;
        waiting.phase = IndexProgress::Phase::WaitingForElevation;
        waiting.source = IndexSource::Mft;
        waiting.elevated = false;
        waiting.can_reindex = true;
        publish(std::move(waiting));
        return;
    }

    const std::vector<VolumeInfo> volumes = enumerate_ntfs_volumes();
    if (volumes.empty()) {
        if (settings.index_mode == IndexMode::Mft) {
            IndexProgress error;
            error.phase = IndexProgress::Phase::Error;
            error.source = IndexSource::Mft;
            error.detail = core::tr(L"No NTFS volumes were found.");
            error.can_reindex = true;
            publish(std::move(error));
            return;
        }
        BuildFolders();
        return;
    }
    BuildMft(volumes, elevated);
}

void Indexer::BuildApps() {
    std::vector<std::wstring> roots;
    const KNOWNFOLDERID ids[] = { FOLDERID_CommonPrograms, FOLDERID_Programs };
    for (const KNOWNFOLDERID& id : ids) {
        std::wstring path = known_folder(id);
        if (!path.empty()) {
            roots.push_back(std::move(path));
        }
    }
    apps_.Build(roots);
    set_counts();
}

void Indexer::BuildFolders() {
    bool force = false;
    {
        std::lock_guard lock(mutex_);
        force = force_rebuild_;
        force_rebuild_ = false;
    }
    const Settings settings = [this] {
        std::lock_guard lock(mutex_);
        return settings_;
    }();
    const ExclusionRules exclusions = exclusion_rules(settings);
    const std::wstring signature_path = folder_cache_path_ + L".exclusions";
    const std::string wanted_signature = core::wide_to_utf8(exclusion_signature(exclusions));
    std::string cached_signature = read_text_file(signature_path);
    if (cached_signature.empty() && !folder_cache_path_.empty()) {
        // Caches written before exclusions existed were built without any.
        cached_signature = "00";
    }
    const bool exclusions_match = cached_signature == wanted_signature;

    if (!force && exclusions_match && !folder_cache_path_.empty()) {
        set_phase(IndexProgress::Phase::LoadingCache, IndexSource::Folders);
        if (index_.Load(folder_cache_path_)) {
            const EntryCounts cached_counts = index_.counts();
            if (cached_counts.files + cached_counts.folders > 0) {
                BuildApps();
                set_counts();
                IndexProgress ready;
                ready.phase = IndexProgress::Phase::Ready;
                ready.source = IndexSource::Folders;
                ready.elevated = platform::is_elevated();
                ready.can_reindex = true;
                ready.live_updates = false;
                ready.elapsed_ms = std::chrono::duration<double, std::milli>(
                                       std::chrono::steady_clock::now() - build_started_)
                                       .count();
                ready.files = cached_counts.files;
                ready.folders = cached_counts.folders;
                ready.apps = apps_.size();
                ready.volumes = index_.volumes().size();
                publish(std::move(ready));
                return;
            }
        }
    }

    set_phase(IndexProgress::Phase::ReadingFolders, IndexSource::Folders);
    index_.Clear();
    std::vector<std::wstring> roots = settings.folders.empty() ? default_folder_roots()
                                                               : settings.folders;
    const FolderScanResult result = scan_folders(
        index_, roots, exclusions, [this] { return stop_requested(); },
        [this](std::uint64_t files, std::uint64_t folders, const std::wstring& current) {
            (void)files;
            (void)folders;
            std::lock_guard lock(mutex_);
            status_.detail = current;
        });
    if (stop_requested()) {
        return;
    }
    index_.FinalizePaths();
    BuildApps();
    set_counts();
    if (!folder_cache_path_.empty()) {
        index_.Save(folder_cache_path_);
        write_text_file(signature_path, wanted_signature);
    }
    IndexProgress ready;
    ready.phase = result.files == 0 && result.folders == 0 ? IndexProgress::Phase::Error
                                                           : IndexProgress::Phase::Ready;
    ready.source = IndexSource::Folders;
    ready.elevated = platform::is_elevated();
    ready.can_reindex = true;
    ready.live_updates = false;
    ready.excluded = result.excluded;
    ready.elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                  build_started_)
            .count();
    if (ready.phase == IndexProgress::Phase::Error) {
        ready.detail = core::tr(L"No folders could be read.");
    }
    EntryCounts counts = index_.counts();
    ready.files = counts.files;
    ready.folders = counts.folders;
    ready.apps = apps_.size();
    publish(std::move(ready));
}

void Indexer::BuildMft(const std::vector<VolumeInfo>& volumes, bool elevated) {
    set_phase(IndexProgress::Phase::LoadingCache, IndexSource::Mft);
    {
        std::lock_guard lock(mutex_);
        status_.elevated = elevated;
    }

    bool cache_usable = !cache_path_.empty() && index_.Load(cache_path_);
    std::vector<VolumeInfo> cached_volumes = index_.volumes();
    std::vector<JournalInfo> journals(volumes.size());
    if (cache_usable) {
        if (cached_volumes.size() != volumes.size()) {
            cache_usable = false;
        }
    }
    if (cache_usable) {
        for (std::size_t index = 0; index < volumes.size(); ++index) {
            DWORD error = ERROR_SUCCESS;
            if (!query_journal(volumes[index].device, journals[index], error)) {
                cache_usable = false;
                break;
            }
            const auto found = std::find_if(cached_volumes.begin(), cached_volumes.end(),
                                            [&](const VolumeInfo& cached) {
                                                return volume_matches(cached, volumes[index]);
                                            });
            if (found == cached_volumes.end()) {
                cache_usable = false;
                break;
            }
            if (found->serial != 0 && volumes[index].serial != 0 &&
                found->serial != volumes[index].serial) {
                cache_usable = false;
                break;
            }
            if (found->journal_id != 0 && found->journal_id != journals[index].journal_id) {
                cache_usable = false;
                break;
            }
            if (found->cached_usn < journals[index].first_usn) {
                cache_usable = false;
                break;
            }
        }
    }

    if (cache_usable) {
        bool caught_up = true;
        for (std::size_t index = 0; index < volumes.size() && caught_up; ++index) {
            std::uint32_t volume_id = 0;
            bool found = false;
            const std::vector<VolumeInfo> loaded = index_.volumes();
            for (std::size_t id = 0; id < loaded.size(); ++id) {
                if (volume_matches(loaded[id], volumes[index])) {
                    volume_id = static_cast<std::uint32_t>(id);
                    found = true;
                    break;
                }
            }
            if (!found) {
                caught_up = false;
                break;
            }
            const std::uint64_t start_usn = loaded[volume_id].cached_usn;
            index_.SetVolumeJournal(volume_id, journals[index].journal_id, start_usn,
                                    journals[index].next_usn, journals[index].first_usn);
            const CatchUpResult result = catch_up(
                index_, volume_id, volumes[index], start_usn,
                [this] { return stop_requested(); });
            if (result.needs_rebuild || !result.ok) {
                caught_up = false;
                break;
            }
            index_.SetVolumeJournal(volume_id, journals[index].journal_id, result.next_usn,
                                    result.next_usn, journals[index].first_usn);
        }
        if (caught_up && !stop_requested()) {
            BuildApps();
            set_counts();
            IndexProgress ready;
            ready.phase = IndexProgress::Phase::Ready;
            ready.source = IndexSource::Mft;
            ready.elevated = elevated;
            ready.can_reindex = true;
            ready.live_updates = true;
            ready.elapsed_ms = std::chrono::duration<double, std::milli>(
                                   std::chrono::steady_clock::now() - build_started_)
                                   .count();
            EntryCounts counts = index_.counts();
            ready.files = counts.files;
            ready.folders = counts.folders;
            ready.apps = apps_.size();
            ready.volumes = volumes.size();
            publish(std::move(ready));
            if (!cache_path_.empty()) {
                index_.Save(cache_path_);
            }
            return;
        }
    }

    index_.Clear();
    const Settings settings = [this] {
        std::lock_guard lock(mutex_);
        return settings_;
    }();
    for (const VolumeInfo& volume : volumes) {
        if (stop_requested()) {
            return;
        }
        JournalInfo journal;
        DWORD error = ERROR_SUCCESS;
        if (!query_journal(volume.device, journal, error)) {
            if (settings.index_mode == IndexMode::Auto &&
                (error == ERROR_ACCESS_DENIED || error == ERROR_PRIVILEGE_NOT_HELD)) {
                BuildFolders();
                return;
            }
            IndexProgress failure;
            failure.phase = IndexProgress::Phase::Error;
            failure.source = IndexSource::Mft;
            failure.detail = platform::format_win32_error(error);
            failure.can_reindex = true;
            publish(std::move(failure));
            return;
        }
        const std::uint32_t volume_id = index_.AddVolume(volume);
        if (volume_id == kInvalidEntry) {
            continue;
        }
        {
            std::lock_guard lock(mutex_);
            status_.phase = IndexProgress::Phase::ReadingMft;
            status_.volume = volume.root;
            status_.detail = volume.root;
            status_.volumes = volumes.size();
        }
        const MftResult result = enumerate_mft(
            index_, volume_id, volume, [this] { return stop_requested(); },
            [this](std::uint64_t records) {
                (void)records;
                set_counts();
            });
        if (stop_requested()) {
            return;
        }
        if (!result.ok) {
            if (settings.index_mode == IndexMode::Auto &&
                (result.access_denied || result.unsupported_version)) {
                BuildFolders();
                return;
            }
            IndexProgress failure;
            failure.phase = IndexProgress::Phase::Error;
            failure.source = IndexSource::Mft;
            failure.detail = result.unsupported_version
                                 ? core::tr(L"The USN record version is not supported.")
                                 : platform::format_win32_error(result.error);
            failure.can_reindex = true;
            publish(std::move(failure));
            return;
        }
        const CatchUpResult catch_up_result = catch_up(
            index_, volume_id, volume, journal.next_usn,
            [this] { return stop_requested(); });
        if (stop_requested()) {
            return;
        }
        const std::uint64_t next_usn =
            catch_up_result.ok ? catch_up_result.next_usn : journal.next_usn;
        index_.SetVolumeJournal(volume_id, journal.journal_id,
                                next_usn, next_usn, journal.first_usn);
    }

    index_.Finalize();
    BuildApps();
    set_counts();
    IndexProgress ready;
    ready.phase = IndexProgress::Phase::Ready;
    ready.source = IndexSource::Mft;
    ready.elevated = elevated;
    ready.can_reindex = true;
    ready.live_updates = true;
    ready.elapsed_ms = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - build_started_)
                           .count();
    EntryCounts counts = index_.counts();
    ready.files = counts.files;
    ready.folders = counts.folders;
    ready.apps = apps_.size();
    ready.volumes = volumes.size();
    publish(std::move(ready));
    if (!cache_path_.empty()) {
        index_.Save(cache_path_);
    }
}

} // namespace uf::core::search
