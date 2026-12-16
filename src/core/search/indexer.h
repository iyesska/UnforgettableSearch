#pragma once

#include "core/search/app_index.h"
#include "core/search/index.h"
#include "core/search/types.h"
#include "core/storage/settings.h"

#include <chrono>
#include <cstdint>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace uf::core::search {

/// Owns the file and app indexes. One background thread builds them, keeps the
/// USN journal applied and republishes progress; queries never block on I/O.
class Indexer {
public:
    explicit Indexer(std::wstring cache_path);
    ~Indexer();

    Indexer(const Indexer&) = delete;
    Indexer& operator=(const Indexer&) = delete;

    void Start(const Settings& settings);
    void Reindex(const Settings& settings);
    void Stop(bool save_cache = true);

    [[nodiscard]] IndexProgress status() const;
    [[nodiscard]] bool ready() const;
    [[nodiscard]] std::uint64_t revision() const;

    [[nodiscard]] FileIndex& index() noexcept;
    [[nodiscard]] const FileIndex& index() const noexcept;
    [[nodiscard]] AppIndex& apps() noexcept;
    [[nodiscard]] const AppIndex& apps() const noexcept;

private:
    void Loop();
    void Build();
    void BuildMft(const std::vector<VolumeInfo>& volumes, bool elevated);
    void BuildFolders();
    void BuildApps();

    void set_phase(IndexProgress::Phase phase, IndexSource source);
    void set_counts();
    void publish(IndexProgress progress);
    [[nodiscard]] bool stop_requested() const;
    [[nodiscard]] bool reindex_requested() const;
    void wait_for(std::chrono::milliseconds duration);
    void sleep_while_ready();

    std::wstring cache_path_;
    std::wstring folder_cache_path_;
    FileIndex index_;
    AppIndex apps_;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    Settings settings_;
    IndexProgress status_;
    bool stopping_ = false;
    bool reindex_ = false;
    bool force_rebuild_ = false;
    bool started_ = false;
    std::chrono::steady_clock::time_point build_started_{};
    std::thread worker_;
};

} // namespace uf::core::search
