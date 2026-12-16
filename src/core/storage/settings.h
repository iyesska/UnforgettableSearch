#pragma once

#include "core/text/localization.h"

#include <string>
#include <vector>

namespace uf::core {

enum class ThemeMode {
    System,
    Dark,
    Light,
};

enum class IndexMode {
    /// Prefer the MFT when the process is elevated, otherwise index folders.
    Auto,
    /// Require the MFT and surface the elevation state when it is unavailable.
    Mft,
    /// Always use the folder index.
    Folders,
};

struct Settings {
    Language language = Language::System;
    ThemeMode theme = ThemeMode::System;
    IndexMode index_mode = IndexMode::Auto;

    bool always_on_top = false;
    bool open_at_signin = false;
    bool hide_on_focus_loss = false;
    bool show_hidden = false;
    bool exclude_hidden = false;
    bool exclude_system = false;
    bool welcome_seen = false;

    bool has_window_position = false;
    int window_x = 0;
    int window_y = 0;
    int window_width = 880;
    int window_height = 620;

    /// Most recent first. Bounded by the loader and the window.
    std::vector<std::wstring> recent;
    /// Extra folders to index when the MFT is unavailable. Empty means the
    /// known user folders.
    std::vector<std::wstring> folders;
    /// Folders whose subtrees are left out of the index and the results.
    std::vector<std::wstring> excluded_folders;
    /// Name wildcards such as `*.tmp` or `node_modules`; a matching folder also
    /// hides its descendants.
    std::vector<std::wstring> excluded_patterns;
};

/// `%LOCALAPPDATA%\UnforgettableSearch\settings.ini`
[[nodiscard]] std::wstring default_settings_path();
/// `%LOCALAPPDATA%\UnforgettableSearch\index`
[[nodiscard]] std::wstring default_index_dir();
/// `%LOCALAPPDATA%\UnforgettableSearch`
[[nodiscard]] std::wstring default_data_dir();

[[nodiscard]] Settings load_settings(const std::wstring& path);
void save_settings(const std::wstring& path, const Settings& settings);

} // namespace uf::core
