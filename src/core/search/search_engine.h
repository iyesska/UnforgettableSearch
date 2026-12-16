#pragma once

#include "core/search/app_index.h"
#include "core/search/exclusions.h"
#include "core/search/index.h"
#include "core/search/types.h"

#include <windows.h>

#include <cstdint>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace uf::core::search {

/// Coordinates one search at a time on a background thread and posts the latest
/// result set to the window. Queries are already parallel inside FileIndex.
class SearchEngine {
public:
    SearchEngine(FileIndex& index, AppIndex& apps);
    ~SearchEngine();

    SearchEngine(const SearchEngine&) = delete;
    SearchEngine& operator=(const SearchEngine&) = delete;

    void Start(HWND notify, UINT message);
    void Stop();

    void Submit(std::wstring text, Filter filter, SortMode sort, std::size_t limit,
                bool show_hidden, ExclusionRules exclusions);

private:
    struct Request {
        std::uint64_t generation = 0;
        std::wstring text;
        Filter filter = Filter::All;
        SortMode sort = SortMode::Relevance;
        std::size_t limit = 200;
        bool show_hidden = false;
        ExclusionRules exclusions;
    };

    void Loop();
    [[nodiscard]] SearchResults Run(const Request& request) const;

    FileIndex& index_;
    AppIndex& apps_;
    HWND notify_ = nullptr;
    UINT message_ = 0;

    std::mutex mutex_;
    std::condition_variable wake_;
    Request request_;
    std::uint64_t requested_generation_ = 0;
    std::uint64_t completed_generation_ = 0;
    bool stopping_ = false;
    bool running_ = false;
    std::thread worker_;
};

} // namespace uf::core::search
