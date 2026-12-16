#include "core/search/search_engine.h"

#include "core/search/query.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iterator>

namespace uf::core::search {

SearchEngine::SearchEngine(FileIndex& index, AppIndex& apps) : index_(index), apps_(apps) {}

SearchEngine::~SearchEngine() {
    Stop();
}

void SearchEngine::Start(HWND notify, UINT message) {
    std::lock_guard lock(mutex_);
    if (running_) {
        notify_ = notify;
        message_ = message;
        return;
    }
    notify_ = notify;
    message_ = message;
    stopping_ = false;
    running_ = true;
    worker_ = std::thread([this] { Loop(); });
}

void SearchEngine::Stop() {
    std::thread worker;
    {
        std::lock_guard lock(mutex_);
        if (!running_) {
            return;
        }
        stopping_ = true;
        wake_.notify_all();
        worker = std::move(worker_);
        running_ = false;
    }
    if (worker.joinable()) {
        worker.join();
    }
}

void SearchEngine::Submit(std::wstring text, Filter filter, SortMode sort, std::size_t limit,
                          bool show_hidden, ExclusionRules exclusions) {
    std::lock_guard lock(mutex_);
    request_.text = std::move(text);
    request_.filter = filter;
    request_.sort = sort;
    request_.limit = std::clamp<std::size_t>(limit, 1, 1000);
    request_.show_hidden = show_hidden;
    request_.exclusions = std::move(exclusions);
    request_.generation = ++requested_generation_;
    wake_.notify_one();
}

void SearchEngine::Loop() {
    for (;;) {
        Request request;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] {
                return stopping_ || requested_generation_ != completed_generation_;
            });
            if (stopping_) {
                return;
            }
            request = request_;
        }

        SearchResults results = Run(request);
        bool stale = false;
        {
            std::lock_guard lock(mutex_);
            completed_generation_ = request.generation;
            stale = requested_generation_ > request.generation;
        }
        if (stale) {
            continue;
        }
        HWND target = nullptr;
        UINT message = 0;
        {
            std::lock_guard lock(mutex_);
            target = notify_;
            message = message_;
        }
        if (target != nullptr && message != 0) {
            auto* payload = new SearchResults(std::move(results));
            if (PostMessageW(target, message, 0, reinterpret_cast<LPARAM>(payload)) == FALSE) {
                delete payload;
            }
        }
    }
}

SearchResults SearchEngine::Run(const Request& request) const {
    const auto started = std::chrono::steady_clock::now();
    SearchResults results;
    results.generation = request.generation;
    results.query = request.text;
    results.filter = request.filter;
    if (request.text.empty() && request.filter == Filter::All) {
        results.elapsed_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                .count();
        return results;
    }

    const Query query = parse_query(request.text);
    if (request.filter != Filter::Apps && !query.apps_only) {
        results = index_.Search(query, request.filter, request.sort, request.limit,
                                request.show_hidden, request.generation, request.exclusions);
        results.query = request.text;
        results.filter = request.filter;
    }

    const bool type_allows_apps = !query.folders_only && !query.files_only &&
                                  query.paths.empty() && query.excluded_paths.empty() &&
                                  query.drives.empty();
    const bool apps_allowed =
        query.apps_only || (type_allows_apps && (request.filter == Filter::All ||
                                                 request.filter == Filter::Apps));
    if (!apps_allowed) {
        results.elapsed_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                .count();
        return results;
    }

    const std::vector<AppEntry> apps = apps_.snapshot();
    std::vector<SearchResultItem> app_items;
    app_items.reserve(std::min<std::size_t>(apps.size(), request.limit));
    std::uint64_t app_matches = 0;
    for (const AppEntry& app : apps) {
        int score = 0;
        if (!app_name_matches(app.name, query, &score)) {
            continue;
        }
        ++app_matches;
        SearchResultItem item;
        item.name = app.name;
        item.path = app.shortcut;
        item.location = std::filesystem::path(app.shortcut).parent_path().wstring();
        item.app_entry = true;
        item.app_target = app.target;
        item.score = score;
        if (request.filter == Filter::Apps || query.apps_only) {
            if (app_items.size() < request.limit) {
                app_items.push_back(std::move(item));
            } else {
                const auto worst = std::min_element(
                    app_items.begin(), app_items.end(),
                    [](const SearchResultItem& left, const SearchResultItem& right) {
                        return left.score < right.score;
                    });
                if (worst != app_items.end() && score > worst->score) {
                    *worst = std::move(item);
                }
            }
        } else {
            app_items.push_back(std::move(item));
        }
    }

    if (request.filter == Filter::Apps || query.apps_only) {
        std::sort(app_items.begin(), app_items.end(),
                  [](const SearchResultItem& left, const SearchResultItem& right) {
                      if (left.score != right.score) {
                          return left.score > right.score;
                      }
                      return fold_case(left.name) < fold_case(right.name);
                  });
        if (app_items.size() > request.limit) {
            app_items.resize(request.limit);
        }
        results.items = std::move(app_items);
        results.total_matches = app_matches;
        results.scanned = 0;
        results.truncated = app_matches > results.items.size();
        results.elapsed_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                .count();
        return results;
    }

    const std::uint64_t file_matches = results.total_matches;
    results.items.insert(results.items.end(), std::make_move_iterator(app_items.begin()),
                         std::make_move_iterator(app_items.end()));
    results.total_matches = file_matches + app_matches;

    if (request.sort == SortMode::Name) {
        std::sort(results.items.begin(), results.items.end(),
                  [](const SearchResultItem& left, const SearchResultItem& right) {
                      const std::wstring left_name = fold_case(left.name);
                      const std::wstring right_name = fold_case(right.name);
                      if (left_name != right_name) {
                          return left_name < right_name;
                      }
                      return left.app_entry < right.app_entry;
                  });
    } else if (request.sort == SortMode::Kind) {
        const auto rank = [](const SearchResultItem& item) {
            if (item.app_entry) {
                return 2;
            }
            return item.folder ? 0 : 1;
        };
        std::sort(results.items.begin(), results.items.end(),
                  [&](const SearchResultItem& left, const SearchResultItem& right) {
                      if (rank(left) != rank(right)) {
                          return rank(left) < rank(right);
                      }
                      return fold_case(left.name) < fold_case(right.name);
                  });
    } else {
        std::sort(results.items.begin(), results.items.end(),
                  [](const SearchResultItem& left, const SearchResultItem& right) {
                      if (left.score != right.score) {
                          return left.score > right.score;
                      }
                      if (left.name.size() != right.name.size()) {
                          return left.name.size() < right.name.size();
                      }
                      return fold_case(left.name) < fold_case(right.name);
                  });
    }
    if (results.items.size() > request.limit) {
        results.items.resize(request.limit);
    }
    results.truncated = results.total_matches > results.items.size();
    results.elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    return results;
}

} // namespace uf::core::search
