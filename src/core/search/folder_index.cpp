#include "core/search/folder_index.h"

#include "core/search/exclusions.h"
#include "core/search/query.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <unordered_set>

namespace uf::core::search {
namespace {

std::wstring known_folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path)) && path != nullptr) {
        std::wstring result(path);
        CoTaskMemFree(path);
        return result;
    }
    return {};
}

std::wstring extended_path(const std::wstring& path) {
    if (path.size() < 240 || path.rfind(L"\\\\?\\", 0) == 0) {
        return path;
    }
    if (path.rfind(L"\\\\", 0) == 0) {
        return L"\\\\?\\UNC\\" + path.substr(2);
    }
    return L"\\\\?\\" + path;
}

std::wstring folder_name(std::wstring_view path) {
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring_view::npos ? std::wstring(path)
                                            : std::wstring(path.substr(slash + 1));
}

struct ScanContext {
    FileIndex& index;
    const ExclusionRules& exclusions;
    const std::function<bool()>& should_stop;
    const std::function<void(std::uint64_t, std::uint64_t, const std::wstring&)>& progress;
    FolderScanResult result;
    std::uint64_t since_progress = 0;
};

bool scan_directory(ScanContext& context, const std::wstring& directory, unsigned depth) {
    if (depth > 64 || context.should_stop()) {
        return !context.should_stop();
    }
    WIN32_FIND_DATAW data{};
    const std::wstring pattern = extended_path(directory) + L"\\*";
    HANDLE handle = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data,
                                     FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (handle == INVALID_HANDLE_VALUE) {
        return true;
    }

    do {
        const std::wstring_view name = data.cFileName;
        if (name == L"." || name == L"..") {
            continue;
        }
        if (context.should_stop()) {
            FindClose(handle);
            context.result.canceled = true;
            return false;
        }
        const std::wstring full = directory + L"\\" + std::wstring(name);
        const bool is_directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const bool is_reparse = (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        const bool hidden = (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
        const bool system = (data.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) != 0;
        if (item_is_excluded(name, full, hidden, system, context.exclusions)) {
            ++context.result.excluded;
            continue;
        }
        context.index.AddPath(full, is_directory, data.dwFileAttributes);
        if (is_directory) {
            context.result.folders += 1;
        } else {
            context.result.files += 1;
        }
        ++context.since_progress;
        if (context.since_progress >= 2048) {
            context.since_progress = 0;
            if (context.progress) {
                context.progress(context.result.files, context.result.folders, directory);
            }
        }
        if (is_directory && !is_reparse) {
            if (!scan_directory(context, full, depth + 1)) {
                FindClose(handle);
                return false;
            }
        }
    } while (FindNextFileW(handle, &data) != FALSE);

    FindClose(handle);
    return true;
}

} // namespace

std::vector<std::wstring> default_folder_roots() {
    const std::array<KNOWNFOLDERID, 7> folders{
        FOLDERID_Desktop, FOLDERID_Documents, FOLDERID_Downloads, FOLDERID_Pictures,
        FOLDERID_Music,   FOLDERID_Videos,    FOLDERID_OneDrive,
    };
    std::vector<std::wstring> roots;
    std::unordered_set<std::wstring> seen;
    for (const KNOWNFOLDERID& id : folders) {
        std::wstring path = known_folder(id);
        if (path.empty()) {
            continue;
        }
        while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) {
            path.pop_back();
        }
        std::error_code error;
        if (!std::filesystem::is_directory(path, error) || error) {
            continue;
        }
        if (seen.insert(fold_case(path)).second) {
            roots.push_back(std::move(path));
        }
    }
    return roots;
}

FolderScanResult scan_folders(
    FileIndex& index, const std::vector<std::wstring>& roots,
    const ExclusionRules& exclusions, const std::function<bool()>& should_stop,
    const std::function<void(std::uint64_t files, std::uint64_t folders,
                             const std::wstring& current)>& progress) {
    ScanContext context{ index, exclusions, should_stop, progress, {}, 0 };
    for (const std::wstring& root : roots) {
        if (context.should_stop()) {
            context.result.canceled = true;
            break;
        }
        if (path_is_excluded(root, exclusions) ||
            name_is_excluded(folder_name(root), exclusions)) {
            ++context.result.excluded;
            continue;
        }
        scan_directory(context, root, 0);
    }
    if (progress) {
        progress(context.result.files, context.result.folders, L"");
    }
    return context.result;
}

} // namespace uf::core::search

