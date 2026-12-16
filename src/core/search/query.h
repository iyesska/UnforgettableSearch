#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace uf::core::search {

struct QueryTerm {
    std::wstring text;
    bool negative = false;
    bool wildcard = false;
};

struct Query {
    std::wstring raw;
    std::vector<QueryTerm> terms;
    std::vector<std::wstring> extensions;
    std::vector<std::wstring> excluded_extensions;
    std::vector<std::wstring> paths;
    std::vector<std::wstring> excluded_paths;
    std::vector<std::wstring> drives;
    bool folders_only = false;
    bool files_only = false;
    bool apps_only = false;
    bool case_sensitive = false;

    [[nodiscard]] bool empty() const noexcept {
        return terms.empty() && extensions.empty() && excluded_extensions.empty() &&
               paths.empty() && excluded_paths.empty() && drives.empty() && !folders_only &&
               !files_only && !apps_only;
    }
    [[nodiscard]] bool has_type_filter() const noexcept {
        return folders_only || files_only || apps_only;
    }
};

/// Parses the Everything-style subset documented in README.md. Recognized
/// prefixes are ext:, path:, file:, folder:, type:, drive:, in: and case:.
/// Everything else is a case-insensitive name term; `!` or `-` negates it.
[[nodiscard]] Query parse_query(std::wstring_view text);

/// ASCII-first case folding. Non-ASCII characters use towlower.
[[nodiscard]] std::wstring fold_case(std::wstring_view text);

[[nodiscard]] bool contains_folded(std::wstring_view haystack, std::wstring_view needle);
[[nodiscard]] bool contains_exact(std::wstring_view haystack, std::wstring_view needle);
[[nodiscard]] bool wildcard_match_folded(std::wstring_view text, std::wstring_view pattern);

/// True when the name satisfies every positive term, no negative term, and the
/// extension filters. `score` receives the relevance contribution.
[[nodiscard]] bool name_matches(std::wstring_view name, const Query& query, int* score);

/// Matching for Start Menu names, which have no extension or path.
[[nodiscard]] bool app_name_matches(std::wstring_view name, const Query& query, int* score);

/// Score used for names that match a query with no text terms (for example,
/// `ext:png`). Shorter names and shallower items win.
[[nodiscard]] int baseline_score(std::wstring_view name, bool folder, unsigned depth);

} // namespace uf::core::search
