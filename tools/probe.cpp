// Developer probe: scans the default folder roots, then runs a handful of
// queries so index size, matches and latency can be inspected without the UI.
#include "core/search/folder_index.h"
#include "core/search/index.h"
#include "core/search/query.h"

#include <windows.h>
#include <objbase.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using uf::core::search::FileIndex;
using uf::core::search::Filter;
using uf::core::search::IndexSource;
using uf::core::search::SortMode;

void run_query(const FileIndex& index, const wchar_t* text) {
    const auto started = std::chrono::steady_clock::now();
    const auto query = uf::core::search::parse_query(text);
    const auto results = index.Search(query, Filter::All, SortMode::Relevance, 20, false, 1);
    const double elapsed =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    std::wprintf(L"%-18s %8llu matches  %8.2f ms  (%zu shown)\n", text,
                 static_cast<unsigned long long>(results.total_matches), elapsed,
                 results.items.size());
    for (std::size_t row = 0; row < results.items.size() && row < 5; ++row) {
        std::wprintf(L"    %s\n", results.items[row].path.c_str());
    }
}

} // namespace

int wmain() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    FileIndex index;
    const std::vector<std::wstring> roots = uf::core::search::default_folder_roots();
    std::wprintf(L"roots: %zu\n", roots.size());
    for (const std::wstring& root : roots) {
        std::wprintf(L"  %s\n", root.c_str());
    }

    const auto started = std::chrono::steady_clock::now();
    const auto scan = uf::core::search::scan_folders(
        index, roots, uf::core::search::ExclusionRules{}, [] { return false; },
        [](std::uint64_t files, std::uint64_t folders, const std::wstring& current) {
            if ((files + folders) % 50000 < 2048) {
                std::wprintf(L"  scanned %llu files, %llu folders — %s\n",
                             static_cast<unsigned long long>(files),
                             static_cast<unsigned long long>(folders), current.c_str());
            }
        });
    index.FinalizePaths();
    const double scan_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    const auto counts = index.counts();
    std::wprintf(L"scan: %llu files, %llu folders in %.0f ms, entries=%zu\n",
                 static_cast<unsigned long long>(scan.files),
                 static_cast<unsigned long long>(scan.folders), scan_ms, index.entry_count());

    run_query(index, L"ext:md");
    run_query(index, L"ext:png");
    run_query(index, L".png");
    run_query(index, L"readme");
    run_query(index, L"unforgettable");
    run_query(index, L"ext:cpp");
    run_query(index, L"path:Downloads ext:md");

    (void)counts;
    CoUninitialize();
    return 0;
}
