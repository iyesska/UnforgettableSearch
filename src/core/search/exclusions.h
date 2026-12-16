#pragma once

#include "core/storage/settings.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace uf::core::search {

/// Index exclusions applied while scanning folders and while searching.
/// Folder paths and name patterns are stored folded and normalized.
struct ExclusionRules {
    std::vector<std::wstring> folders;
    std::vector<std::wstring> patterns;
    bool hidden = false;
    bool system = false;

    [[nodiscard]] bool empty() const noexcept {
        return folders.empty() && patterns.empty() && !hidden && !system;
    }
};

/// Builds normalized, de-duplicated rules from the persisted settings.
[[nodiscard]] ExclusionRules exclusion_rules(const Settings& settings);

/// Normalizes a user-entered folder path: quotes removed, slashes unified,
/// extended prefix removed, trailing separator removed and case folded.
/// Returns an empty string when the value is not an absolute path.
[[nodiscard]] std::wstring normalize_exclusion_folder(std::wstring_view path);

/// Normalizes a file/folder name pattern and folds its case. Patterns are
/// matched against a single name, not a full path, so separators are rejected.
[[nodiscard]] std::wstring normalize_exclusion_pattern(std::wstring_view pattern);

/// True when `full_path` is the excluded folder or lives under it.
[[nodiscard]] bool path_is_excluded(std::wstring_view full_path,
                                    const ExclusionRules& rules);

/// True when the name matches one of the excluded wildcard patterns.
[[nodiscard]] bool name_is_excluded(std::wstring_view name,
                                    const ExclusionRules& rules);

/// Combines the name, attribute and path checks. `full_path` may be empty when
/// the caller only has a name.
[[nodiscard]] bool item_is_excluded(std::wstring_view name, std::wstring_view full_path,
                                    bool hidden, bool system,
                                    const ExclusionRules& rules);

/// Stable, order-independent signature used to invalidate the folder cache.
[[nodiscard]] std::wstring exclusion_signature(const ExclusionRules& rules);

} // namespace uf::core::search
