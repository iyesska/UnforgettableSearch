#include "core/search/app_index.h"

#include "core/search/query.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <unordered_set>

namespace uf::core::search {
namespace {

std::wstring extension_of(std::wstring_view path) {
    const std::size_t dot = path.find_last_of(L'.');
    const std::size_t slash = path.find_last_of(L"\\/");
    if (dot == std::wstring_view::npos || (slash != std::wstring_view::npos && dot < slash)) {
        return {};
    }
    return fold_case(path.substr(dot));
}

std::wstring resolve_shortcut(const std::wstring& path) {
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&link)))) {
        return {};
    }
    std::wstring target;
    IPersistFile* file = nullptr;
    if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) && file != nullptr) {
        if (SUCCEEDED(file->Load(path.c_str(), STGM_READ))) {
            wchar_t buffer[MAX_PATH * 4]{};
            if (SUCCEEDED(link->GetPath(buffer, static_cast<int>(std::size(buffer)), nullptr,
                                        SLGP_UNCPRIORITY))) {
                target = buffer;
            }
        }
        file->Release();
    }
    link->Release();
    return target;
}

bool ignored_name(std::wstring_view name) {
    const std::wstring folded = fold_case(name);
    return folded.find(L"uninstall") != std::wstring::npos ||
           folded.find(L"readme") != std::wstring::npos ||
           folded.find(L"release notes") != std::wstring::npos ||
           folded.find(L"website") != std::wstring::npos;
}

} // namespace

void AppIndex::Build(const std::vector<std::wstring>& roots) {
    std::vector<AppEntry> entries;
    std::unordered_set<std::wstring> seen;
    const bool com_ready = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));

    for (const std::wstring& root : roots) {
        std::error_code error;
        if (!std::filesystem::exists(root, error)) {
            continue;
        }
        std::filesystem::recursive_directory_iterator iterator(
            root, std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::recursive_directory_iterator end;
        while (!error && iterator != end) {
            const std::filesystem::directory_entry& entry = *iterator;
            std::error_code entry_error;
            if (entry.is_regular_file(entry_error) && !entry_error) {
                const std::wstring extension = extension_of(entry.path().native());
                if (extension == L".lnk") {
                    const std::wstring name = entry.path().stem().native();
                    if (!name.empty() && !ignored_name(name)) {
                        const std::wstring key = fold_case(entry.path().native());
                        if (seen.insert(key).second) {
                            AppEntry app;
                            app.name = name;
                            app.shortcut = entry.path().native();
                            app.target = resolve_shortcut(app.shortcut);
                            entries.push_back(std::move(app));
                        }
                    }
                }
            }
            iterator.increment(error);
            if (error) {
                error.clear();
            }
        }
    }

    if (com_ready) {
        CoUninitialize();
    }

    std::sort(entries.begin(), entries.end(), [](const AppEntry& left, const AppEntry& right) {
        return fold_case(left.name) < fold_case(right.name);
    });

    std::unique_lock lock(mutex_);
    entries_ = std::move(entries);
}

void AppIndex::Clear() {
    std::unique_lock lock(mutex_);
    entries_.clear();
}

std::vector<AppEntry> AppIndex::snapshot() const {
    std::shared_lock lock(mutex_);
    return entries_;
}

std::size_t AppIndex::size() const {
    std::shared_lock lock(mutex_);
    return entries_.size();
}

} // namespace uf::core::search
