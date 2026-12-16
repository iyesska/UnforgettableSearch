#include "core/storage/settings.h"

#include "core/text/utf8.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace uf::core {
namespace {

constexpr std::size_t kMaxRecent = 12;

std::wstring known_folder(REFKNOWNFOLDERID id) {
    PWSTR known = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &known)) && known != nullptr) {
        std::wstring path(known);
        CoTaskMemFree(known);
        return path;
    }
    return {};
}

std::wstring ensure_directory(const std::wstring& path) {
    if (path.empty()) {
        return path;
    }
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

std::wstring theme_id(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::Dark:
        return L"dark";
    case ThemeMode::Light:
        return L"light";
    case ThemeMode::System:
    default:
        return L"system";
    }
}

ThemeMode theme_from_id(std::wstring_view id) {
    if (id == L"dark") {
        return ThemeMode::Dark;
    }
    if (id == L"light") {
        return ThemeMode::Light;
    }
    return ThemeMode::System;
}

std::wstring index_mode_id(IndexMode mode) {
    switch (mode) {
    case IndexMode::Mft:
        return L"mft";
    case IndexMode::Folders:
        return L"folders";
    case IndexMode::Auto:
    default:
        return L"auto";
    }
}

IndexMode index_mode_from_id(std::wstring_view id) {
    if (id == L"mft") {
        return IndexMode::Mft;
    }
    if (id == L"folders") {
        return IndexMode::Folders;
    }
    return IndexMode::Auto;
}

bool parse_bool(const std::string& value, bool fallback) {
    if (value == "1" || value == "true" || value == "on") {
        return true;
    }
    if (value == "0" || value == "false" || value == "off") {
        return false;
    }
    return fallback;
}

int parse_int(const std::string& value, int fallback) {
    try {
        return std::stoi(value);
    } catch (...) {
        return fallback;
    }
}

std::unordered_map<std::string, std::string> read_entries(const std::wstring& path) {
    std::unordered_map<std::string, std::string> entries;
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file) {
        return entries;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::size_t split = line.find('=');
        if (split == std::string::npos || split == 0) {
            continue;
        }
        entries.emplace(line.substr(0, split), line.substr(split + 1));
    }
    return entries;
}

std::string value_of(const std::unordered_map<std::string, std::string>& entries,
                     const char* key, const char* fallback = "") {
    const auto found = entries.find(key);
    return found == entries.end() ? std::string(fallback) : found->second;
}

} // namespace

std::wstring default_data_dir() {
    return ensure_directory(known_folder(FOLDERID_LocalAppData) + L"\\UnforgettableSearch");
}

std::wstring default_index_dir() {
    return ensure_directory(default_data_dir() + L"\\index");
}

std::wstring default_settings_path() {
    return default_data_dir() + L"\\settings.ini";
}

Settings load_settings(const std::wstring& path) {
    Settings settings;
    const auto entries = read_entries(path);

    Language parsed = Language::System;
    if (language_from_id(utf8_to_wide(value_of(entries, "general.language", "system")), parsed)) {
        settings.language = parsed;
    }
    settings.theme = theme_from_id(utf8_to_wide(value_of(entries, "general.theme", "system")));
    settings.index_mode = index_mode_from_id(
        utf8_to_wide(value_of(entries, "general.index_mode", "auto")));
    settings.always_on_top = parse_bool(value_of(entries, "general.always_on_top", "0"), false);
    settings.open_at_signin = parse_bool(value_of(entries, "general.open_at_signin", "0"), false);
    settings.hide_on_focus_loss =
        parse_bool(value_of(entries, "general.hide_on_focus_loss", "0"), false);
    settings.show_hidden = parse_bool(value_of(entries, "search.show_hidden", "0"), false);
    settings.exclude_hidden =
        parse_bool(value_of(entries, "general.exclude_hidden", "0"), false);
    settings.exclude_system =
        parse_bool(value_of(entries, "general.exclude_system", "0"), false);
    settings.welcome_seen = parse_bool(value_of(entries, "general.welcome", "0"), false);

    settings.has_window_position =
        parse_bool(value_of(entries, "window.has_position", "0"), false);
    settings.window_x = parse_int(value_of(entries, "window.x", "0"), 0);
    settings.window_y = parse_int(value_of(entries, "window.y", "0"), 0);
    settings.window_width =
        std::clamp(parse_int(value_of(entries, "window.width", "880"), 880), 720, 6000);
    settings.window_height =
        std::clamp(parse_int(value_of(entries, "window.height", "620"), 620), 480, 4000);

    for (std::size_t index = 0; index < kMaxRecent; ++index) {
        const std::string key = "recent." + std::to_string(index);
        std::wstring item = utf8_to_wide(value_of(entries, key.c_str()));
        if (!item.empty()) {
            settings.recent.push_back(std::move(item));
        }
    }
    for (std::size_t index = 0; index < 16; ++index) {
        const std::string key = "folders." + std::to_string(index);
        std::wstring item = utf8_to_wide(value_of(entries, key.c_str()));
        if (!item.empty()) {
            settings.folders.push_back(std::move(item));
        }
    }
    for (std::size_t index = 0; index < 32; ++index) {
        const std::string key = "exclude.folder." + std::to_string(index);
        std::wstring item = utf8_to_wide(value_of(entries, key.c_str()));
        if (!item.empty() && item.size() <= 1024) {
            settings.excluded_folders.push_back(std::move(item));
        }
    }
    for (std::size_t index = 0; index < 32; ++index) {
        const std::string key = "exclude.pattern." + std::to_string(index);
        std::wstring item = utf8_to_wide(value_of(entries, key.c_str()));
        if (!item.empty() && item.size() <= 260) {
            settings.excluded_patterns.push_back(std::move(item));
        }
    }
    return settings;
}

void save_settings(const std::wstring& path, const Settings& settings) {
    const std::filesystem::path target(path);
    const std::filesystem::path temporary = target.wstring() + L".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file) {
        return;
    }
    file << "general.language=" << wide_to_utf8(language_id(settings.language)) << "\n";
    file << "general.theme=" << wide_to_utf8(theme_id(settings.theme)) << "\n";
    file << "general.index_mode=" << wide_to_utf8(index_mode_id(settings.index_mode)) << "\n";
    file << "general.always_on_top=" << (settings.always_on_top ? 1 : 0) << "\n";
    file << "general.open_at_signin=" << (settings.open_at_signin ? 1 : 0) << "\n";
    file << "general.hide_on_focus_loss=" << (settings.hide_on_focus_loss ? 1 : 0) << "\n";
    file << "general.welcome=" << (settings.welcome_seen ? 1 : 0) << "\n";
    file << "search.show_hidden=" << (settings.show_hidden ? 1 : 0) << "\n";
    file << "general.exclude_hidden=" << (settings.exclude_hidden ? 1 : 0) << "\n";
    file << "general.exclude_system=" << (settings.exclude_system ? 1 : 0) << "\n";
    file << "window.has_position=" << (settings.has_window_position ? 1 : 0) << "\n";
    file << "window.x=" << settings.window_x << "\n";
    file << "window.y=" << settings.window_y << "\n";
    file << "window.width=" << settings.window_width << "\n";
    file << "window.height=" << settings.window_height << "\n";

    const std::size_t recent_count = std::min(kMaxRecent, settings.recent.size());
    for (std::size_t index = 0; index < recent_count; ++index) {
        file << "recent." << index << "=" << wide_to_utf8(settings.recent[index]) << "\n";
    }
    const std::size_t folder_count = std::min<std::size_t>(16, settings.folders.size());
    for (std::size_t index = 0; index < folder_count; ++index) {
        file << "folders." << index << "=" << wide_to_utf8(settings.folders[index]) << "\n";
    }
    const std::size_t excluded_folder_count =
        std::min<std::size_t>(32, settings.excluded_folders.size());
    for (std::size_t index = 0; index < excluded_folder_count; ++index) {
        file << "exclude.folder." << index << "="
             << wide_to_utf8(settings.excluded_folders[index]) << "\n";
    }
    const std::size_t excluded_pattern_count =
        std::min<std::size_t>(32, settings.excluded_patterns.size());
    for (std::size_t index = 0; index < excluded_pattern_count; ++index) {
        file << "exclude.pattern." << index << "="
             << wide_to_utf8(settings.excluded_patterns[index]) << "\n";
    }
    file.flush();
    if (!file) {
        file.close();
        DeleteFileW(temporary.c_str());
        return;
    }
    file.close();
    if (MoveFileExW(temporary.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE) {
        DeleteFileW(temporary.c_str());
    }
}

} // namespace uf::core
