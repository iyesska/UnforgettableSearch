#pragma once

#include "core/search/exclusions.h"
#include "core/search/index.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace uf::core::search {

struct FolderScanResult {
    std::uint64_t files = 0;
    std::uint64_t folders = 0;
    std::uint64_t excluded = 0;
    bool canceled = false;
};

/// The known user folders, with OneDrive redirections resolved by the shell.
[[nodiscard]] std::vector<std::wstring> default_folder_roots();

/// Recursive fallback used when the process is not elevated. Reparse points are
/// indexed but never followed, so junctions cannot create cycles. Excluded
/// subtrees are pruned and never entered.
FolderScanResult scan_folders(
    FileIndex& index, const std::vector<std::wstring>& roots,
    const ExclusionRules& exclusions, const std::function<bool()>& should_stop,
    const std::function<void(std::uint64_t files, std::uint64_t folders,
                             const std::wstring& current)>& progress);

} // namespace uf::core::search
