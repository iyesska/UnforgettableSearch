#include "core/search/query.h"

#include <algorithm>
#include <cwctype>
#include <limits>

namespace uf::core::search {
namespace {

wchar_t fold_char(wchar_t value) {
    if (value >= L'A' && value <= L'Z') {
        return static_cast<wchar_t>(value + 32);
    }
    if (value < 128) {
        return value;
    }
    return static_cast<wchar_t>(std::towlower(value));
}

bool is_space(wchar_t value) {
    return value == L' ' || value == L'\t' || value == L'\r' || value == L'\n';
}

std::wstring_view trim(std::wstring_view text) {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

bool consume_prefix(std::wstring_view text, std::wstring_view prefix, std::wstring_view& rest) {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t index = 0; index < prefix.size(); ++index) {
        if (fold_char(text[index]) != fold_char(prefix[index])) {
            return false;
        }
    }
    rest = text.substr(prefix.size());
    return true;
}

std::vector<std::wstring> split_values(std::wstring_view text) {
    std::vector<std::wstring> values;
    std::size_t start = 0;
    for (std::size_t index = 0; index <= text.size(); ++index) {
        const bool end = index == text.size();
        const wchar_t value = end ? L';' : text[index];
        if (value == L';' || value == L',') {
            std::wstring_view part = trim(text.substr(start, index - start));
            if (!part.empty()) {
                values.emplace_back(part);
            }
            start = index + 1;
        }
    }
    return values;
}

std::vector<std::wstring> split_path_segments(std::wstring_view text) {
    std::vector<std::wstring> segments;
    std::size_t start = 0;
    for (std::size_t index = 0; index <= text.size(); ++index) {
        const bool end = index == text.size();
        const wchar_t value = end ? L'\\' : text[index];
        if (value == L'\\' || value == L'/') {
            std::wstring_view part = trim(text.substr(start, index - start));
            if (!part.empty()) {
                segments.emplace_back(part);
            }
            start = index + 1;
        }
    }
    return segments;
}

std::wstring normalize_extension(std::wstring_view value) {
    std::wstring ext = fold_case(trim(value));
    while (!ext.empty() && (ext.front() == L'.' || ext.front() == L'*')) {
        ext.erase(ext.begin());
    }
    return ext;
}

std::wstring normalize_drive(std::wstring_view value) {
    std::wstring drive = fold_case(trim(value));
    while (!drive.empty() && (drive.back() == L'\\' || drive.back() == L'/')) {
        drive.pop_back();
    }
    if (!drive.empty() && drive.back() != L':') {
        drive.push_back(L':');
    }
    return drive;
}

std::vector<std::wstring> tokenize(std::wstring_view text) {
    std::vector<std::wstring> tokens;
    std::wstring current;
    bool quoted = false;
    for (const wchar_t value : text) {
        if (value == L'"') {
            quoted = !quoted;
            continue;
        }
        if (!quoted && is_space(value)) {
            if (!current.empty()) {
                tokens.push_back(std::move(current));
                current.clear();
            }
            continue;
        }
        current.push_back(value);
    }
    if (!current.empty()) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

bool is_boundary(wchar_t value) {
    return value == L' ' || value == L'\t' || value == L'-' || value == L'_' || value == L'.' ||
           value == L',' || value == L';' || value == L':' || value == L'!' || value == L'?' ||
           value == L'(' || value == L')' || value == L'[' || value == L']' || value == L'{' ||
           value == L'}' || value == L'\'' || value == L'"';
}

std::size_t find_folded(std::wstring_view haystack, std::wstring_view needle) {
    if (needle.empty()) {
        return 0;
    }
    if (needle.size() > haystack.size()) {
        return std::wstring_view::npos;
    }
    const wchar_t first = needle.front();
    const std::size_t last = haystack.size() - needle.size();
    for (std::size_t index = 0; index <= last; ++index) {
        if (fold_char(haystack[index]) != first) {
            continue;
        }
        std::size_t cursor = 1;
        while (cursor < needle.size() &&
               fold_char(haystack[index + cursor]) == needle[cursor]) {
            ++cursor;
        }
        if (cursor == needle.size()) {
            return index;
        }
    }
    return std::wstring_view::npos;
}

bool wildcard_match_exact(std::wstring_view text, std::wstring_view pattern) {
    std::size_t text_index = 0;
    std::size_t pattern_index = 0;
    std::size_t star = std::wstring_view::npos;
    std::size_t star_match = 0;

    while (text_index < text.size()) {
        if (pattern_index < pattern.size() &&
            (pattern[pattern_index] == L'?' || text[text_index] == pattern[pattern_index])) {
            ++text_index;
            ++pattern_index;
        } else if (pattern_index < pattern.size() && pattern[pattern_index] == L'*') {
            star = pattern_index++;
            star_match = text_index;
        } else if (star != std::wstring_view::npos) {
            pattern_index = star + 1;
            text_index = ++star_match;
        } else {
            return false;
        }
    }
    while (pattern_index < pattern.size() && pattern[pattern_index] == L'*') {
        ++pattern_index;
    }
    return pattern_index == pattern.size();
}

bool term_matches(std::wstring_view name, const QueryTerm& term, bool case_sensitive) {
    if (term.wildcard) {
        return case_sensitive ? wildcard_match_exact(name, term.text)
                              : wildcard_match_folded(name, term.text);
    }
    if (case_sensitive) {
        return contains_exact(name, term.text);
    }
    return contains_folded(name, term.text);
}

int score_term(std::wstring_view name, const QueryTerm& term, bool case_sensitive) {
    if (term.text.empty()) {
        return 0;
    }
    std::size_t position = std::wstring_view::npos;
    if (term.wildcard) {
        const bool matched = case_sensitive ? wildcard_match_exact(name, term.text)
                                             : wildcard_match_folded(name, term.text);
        if (matched) {
            position = 0;
        }
    } else if (case_sensitive) {
        position = name.find(term.text);
    } else {
        position = find_folded(name, term.text);
    }
    if (position == std::wstring_view::npos) {
        return 0;
    }
    int score = 60;
    if (fold_case(name) == term.text) {
        return 700;
    }
    if (position == 0) {
        score = 340;
    } else if (is_boundary(name[position - 1])) {
        score = 190;
    }
    score -= static_cast<int>(std::min<std::size_t>(position, 120) / 3);
    return std::max(score, 1);
}

bool has_extension(std::wstring_view name, std::wstring_view extension) {
    if (extension.empty() || name.size() <= extension.size()) {
        return false;
    }
    const std::size_t start = name.size() - extension.size();
    if (name[start - 1] != L'.') {
        return false;
    }
    for (std::size_t index = 0; index < extension.size(); ++index) {
        if (fold_char(name[start + index]) != extension[index]) {
            return false;
        }
    }
    return true;
}

bool query_extensions_match(std::wstring_view name, const Query& query) {
    if (!query.extensions.empty()) {
        bool found = false;
        for (const std::wstring& extension : query.extensions) {
            if (has_extension(name, extension)) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    for (const std::wstring& extension : query.excluded_extensions) {
        if (has_extension(name, extension)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::wstring fold_case(std::wstring_view text) {
    std::wstring result;
    result.resize(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        result[index] = fold_char(text[index]);
    }
    return result;
}

bool contains_folded(std::wstring_view haystack, std::wstring_view needle) {
    return find_folded(haystack, needle) != std::wstring_view::npos;
}

bool contains_exact(std::wstring_view haystack, std::wstring_view needle) {
    return haystack.find(needle) != std::wstring_view::npos;
}

bool wildcard_match_folded(std::wstring_view text, std::wstring_view pattern) {
    std::size_t text_index = 0;
    std::size_t pattern_index = 0;
    std::size_t star = std::wstring_view::npos;
    std::size_t star_match = 0;

    while (text_index < text.size()) {
        if (pattern_index < pattern.size() &&
            (pattern[pattern_index] == L'?' ||
             fold_char(text[text_index]) == pattern[pattern_index])) {
            ++text_index;
            ++pattern_index;
        } else if (pattern_index < pattern.size() && pattern[pattern_index] == L'*') {
            star = pattern_index++;
            star_match = text_index;
        } else if (star != std::wstring_view::npos) {
            pattern_index = star + 1;
            text_index = ++star_match;
        } else {
            return false;
        }
    }
    while (pattern_index < pattern.size() && pattern[pattern_index] == L'*') {
        ++pattern_index;
    }
    return pattern_index == pattern.size();
}

Query parse_query(std::wstring_view text) {
    Query query;
    query.raw = std::wstring(text);
    const std::vector<std::wstring> tokens = tokenize(text);

    // Match-case can appear anywhere, so read it before folding the terms.
    for (const std::wstring& token : tokens) {
        std::wstring body = token;
        while (!body.empty() && (body.front() == L'!' || (body.front() == L'-' && body.size() > 1))) {
            body.erase(body.begin());
        }
        std::wstring_view rest;
        if (consume_prefix(body, L"case:", rest)) {
            const std::wstring value = fold_case(trim(rest));
            query.case_sensitive = !(value == L"off" || value == L"0" || value == L"false");
        }
    }

    for (const std::wstring& token : tokens) {
        std::wstring body = token;
        bool negative = false;
        while (!body.empty() && (body.front() == L'!' || (body.front() == L'-' && body.size() > 1))) {
            negative = !negative;
            body.erase(body.begin());
        }
        if (body.empty()) {
            continue;
        }

        std::wstring_view rest;
        if (consume_prefix(body, L"ext:", rest)) {
            const std::vector<std::wstring> values = split_values(rest);
            for (const std::wstring& value : values) {
                std::wstring extension = normalize_extension(value);
                if (extension.empty()) {
                    continue;
                }
                if (negative) {
                    query.excluded_extensions.push_back(std::move(extension));
                } else {
                    query.extensions.push_back(std::move(extension));
                }
            }
            continue;
        }
        if (consume_prefix(body, L"path:", rest)) {
            const std::vector<std::wstring> values = split_values(rest);
            for (const std::wstring& value : values) {
                for (std::wstring& segment : split_path_segments(value)) {
                    if (negative) {
                        query.excluded_paths.push_back(fold_case(segment));
                    } else {
                        query.paths.push_back(fold_case(segment));
                    }
                }
            }
            continue;
        }
        if (consume_prefix(body, L"drive:", rest) || consume_prefix(body, L"in:", rest) ||
            consume_prefix(body, L"vol:", rest)) {
            const std::wstring drive = normalize_drive(rest);
            if (!drive.empty()) {
                query.drives.push_back(drive);
            }
            continue;
        }
        if (consume_prefix(body, L"type:", rest) || consume_prefix(body, L"is:", rest)) {
            const std::wstring value = fold_case(trim(rest));
            if (value == L"folder" || value == L"folders" || value == L"dir" || value == L"dirs") {
                query.folders_only = true;
            } else if (value == L"file" || value == L"files") {
                query.files_only = true;
            } else if (value == L"app" || value == L"apps" || value == L"application" ||
                       value == L"applications") {
                query.apps_only = true;
            } else if (!value.empty()) {
                QueryTerm term;
                term.text = query.case_sensitive ? std::wstring(trim(rest)) : fold_case(trim(rest));
                term.negative = negative;
                term.wildcard = term.text.find_first_of(L"*?") != std::wstring::npos;
                query.terms.push_back(std::move(term));
            }
            continue;
        }
        if (consume_prefix(body, L"folder:", rest)) {
            if (trim(rest).empty()) {
                query.folders_only = true;
            } else {
                QueryTerm term;
                term.text = query.case_sensitive ? std::wstring(trim(rest)) : fold_case(trim(rest));
                term.negative = negative;
                term.wildcard = term.text.find_first_of(L"*?") != std::wstring::npos;
                query.terms.push_back(std::move(term));
                if (!negative) {
                    query.folders_only = true;
                }
            }
            continue;
        }
        if (consume_prefix(body, L"file:", rest)) {
            if (trim(rest).empty()) {
                query.files_only = true;
            } else {
                QueryTerm term;
                term.text = query.case_sensitive ? std::wstring(trim(rest)) : fold_case(trim(rest));
                term.negative = negative;
                term.wildcard = term.text.find_first_of(L"*?") != std::wstring::npos;
                query.terms.push_back(std::move(term));
                if (!negative) {
                    query.files_only = true;
                }
            }
            continue;
        }
        if (consume_prefix(body, L"app:", rest)) {
            if (trim(rest).empty()) {
                query.apps_only = true;
            } else {
                QueryTerm term;
                term.text = query.case_sensitive ? std::wstring(trim(rest)) : fold_case(trim(rest));
                term.negative = negative;
                term.wildcard = term.text.find_first_of(L"*?") != std::wstring::npos;
                query.terms.push_back(std::move(term));
                query.apps_only = true;
            }
            continue;
        }
        if (consume_prefix(body, L"case:", rest)) {
            continue;
        }

        QueryTerm term;
        term.text = query.case_sensitive ? body : fold_case(body);
        term.negative = negative;
        term.wildcard = term.text.find_first_of(L"*?") != std::wstring::npos;
        query.terms.push_back(std::move(term));
    }

    if (query.folders_only && query.files_only) {
        query.folders_only = false;
        query.files_only = false;
    }
    if (query.apps_only) {
        query.folders_only = false;
        query.files_only = false;
    }
    return query;
}

bool name_matches(std::wstring_view name, const Query& query, int* score) {
    if (!query_extensions_match(name, query)) {
        return false;
    }
    int total = 0;
    bool has_positive_term = false;
    for (const QueryTerm& term : query.terms) {
        const bool matches = term_matches(name, term, query.case_sensitive);
        if (term.negative) {
            if (matches) {
                return false;
            }
            continue;
        }
        if (!matches) {
            return false;
        }
        has_positive_term = true;
        total += score_term(name, term, query.case_sensitive);
    }
    if (!has_positive_term) {
        total += std::max(0, 50 - static_cast<int>(std::min<std::size_t>(name.size(), 50)));
    }
    if (score != nullptr) {
        *score = total;
    }
    return true;
}

bool app_name_matches(std::wstring_view name, const Query& query, int* score) {
    if (!query.extensions.empty()) {
        bool allows_lnk = false;
        for (const std::wstring& extension : query.extensions) {
            if (extension == L"lnk" || extension == L"url") {
                allows_lnk = true;
                break;
            }
        }
        if (!allows_lnk) {
            return false;
        }
    }
    for (const std::wstring& extension : query.excluded_extensions) {
        if (extension == L"lnk" || extension == L"url") {
            return false;
        }
    }
    int total = 0;
    bool has_positive_term = false;
    for (const QueryTerm& term : query.terms) {
        const bool matches = term_matches(name, term, query.case_sensitive);
        if (term.negative) {
            if (matches) {
                return false;
            }
            continue;
        }
        if (!matches) {
            return false;
        }
        has_positive_term = true;
        total += score_term(name, term, query.case_sensitive) + 40;
    }
    if (!has_positive_term) {
        total += 30;
    }
    if (score != nullptr) {
        *score = total + 60;
    }
    return true;
}

int baseline_score(std::wstring_view name, bool folder, unsigned depth) {
    int score = 50 - static_cast<int>(std::min<std::size_t>(name.size(), 50));
    score += folder ? 4 : 0;
    score -= static_cast<int>(std::min<unsigned>(depth, 20) * 2);
    return std::max(score, 0);
}

} // namespace uf::core::search
