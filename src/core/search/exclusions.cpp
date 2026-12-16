#include "core/search/exclusions.h"

#include "core/search/query.h"

#include <algorithm>
#include <cwctype>

namespace uf::core::search {
namespace {

std::wstring_view trim(std::wstring_view text) {
    while (!text.empty() && std::iswspace(text.front()) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::iswspace(text.back()) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::wstring balance_path(std::wstring text) {
    for (wchar_t& character : text) {
        if (character == L'/') {
            character = L'\\';
        }
    }
    // A quoted path is common when it is pasted from Explorer.
    if (text.size() >= 2 && ((text.front() == L'"' && text.back() == L'"') ||
                             (text.front() == L'\'' && text.back() == L'\''))) {
        text = text.substr(1, text.size() - 2);
    }
    if (text.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        text = L"\\\\" + text.substr(8);
    } else if (text.rfind(L"\\\\?\\", 0) == 0) {
        text = text.substr(4);
    }
    while (text.size() > 3 && text.back() == L'\\') {
        text.pop_back();
    }
    return text;
}

bool folder_matches(std::wstring_view path, std::wstring_view folder) {
    if (path.size() == folder.size()) {
        return path == folder;
    }
    if (path.size() < folder.size()) {
        return false;
    }
    if (path.compare(0, folder.size(), folder) != 0) {
        return false;
    }
    // Drive roots keep their trailing separator; every other folder was
    // normalized without one, so the next character must be the separator.
    return !folder.empty() && folder.back() == L'\\' ? true : path[folder.size()] == L'\\';
}

} // namespace

ExclusionRules exclusion_rules(const Settings& settings) {
    ExclusionRules rules;
    rules.hidden = settings.exclude_hidden;
    rules.system = settings.exclude_system;
    for (const std::wstring& value : settings.excluded_folders) {
        std::wstring folder = normalize_exclusion_folder(value);
        if (!folder.empty() &&
            std::find(rules.folders.begin(), rules.folders.end(), folder) == rules.folders.end()) {
            rules.folders.push_back(std::move(folder));
        }
    }
    for (const std::wstring& value : settings.excluded_patterns) {
        std::wstring pattern = normalize_exclusion_pattern(value);
        if (!pattern.empty() &&
            std::find(rules.patterns.begin(), rules.patterns.end(), pattern) ==
                rules.patterns.end()) {
            rules.patterns.push_back(std::move(pattern));
        }
    }
    return rules;
}

std::wstring normalize_exclusion_folder(std::wstring_view path) {
    std::wstring text = balance_path(std::wstring(trim(path)));
    if (text.empty()) {
        return {};
    }
    const bool drive_absolute =
        text.size() >= 3 && std::iswalpha(text[0]) != 0 && text[1] == L':' && text[2] == L'\\';
    const bool unc_absolute = text.size() >= 3 && text[0] == L'\\' && text[1] == L'\\';
    if (!drive_absolute && !unc_absolute) {
        return {};
    }
    return fold_case(text);
}

std::wstring normalize_exclusion_pattern(std::wstring_view pattern) {
    std::wstring text(trim(pattern));
    if (text.empty() || text.size() > 260) {
        return {};
    }
    if (text.find_first_of(L"\\/") != std::wstring::npos) {
        return {};
    }
    return fold_case(text);
}

bool path_is_excluded(std::wstring_view full_path, const ExclusionRules& rules) {
    if (rules.folders.empty()) {
        return false;
    }
    std::wstring normalized = balance_path(std::wstring(trim(full_path)));
    if (normalized.empty()) {
        return false;
    }
    const std::wstring folded = fold_case(normalized);
    for (const std::wstring& folder : rules.folders) {
        if (folder_matches(folded, folder)) {
            return true;
        }
    }
    return false;
}

bool name_is_excluded(std::wstring_view name, const ExclusionRules& rules) {
    for (const std::wstring& pattern : rules.patterns) {
        if (wildcard_match_folded(name, pattern)) {
            return true;
        }
    }
    return false;
}

bool item_is_excluded(std::wstring_view name, std::wstring_view full_path, bool hidden,
                      bool system, const ExclusionRules& rules) {
    if (rules.hidden && hidden) {
        return true;
    }
    if (rules.system && system) {
        return true;
    }
    if (name_is_excluded(name, rules)) {
        return true;
    }
    return !full_path.empty() && path_is_excluded(full_path, rules);
}

std::wstring exclusion_signature(const ExclusionRules& rules) {
    std::wstring signature;
    signature.push_back(rules.hidden ? L'1' : L'0');
    signature.push_back(rules.system ? L'1' : L'0');
    std::vector<std::wstring> folders = rules.folders;
    std::vector<std::wstring> patterns = rules.patterns;
    std::sort(folders.begin(), folders.end());
    std::sort(patterns.begin(), patterns.end());
    for (const std::wstring& folder : folders) {
        signature += L"\nf:";
        signature += folder;
    }
    for (const std::wstring& pattern : patterns) {
        signature += L"\np:";
        signature += pattern;
    }
    return signature;
}

} // namespace uf::core::search
