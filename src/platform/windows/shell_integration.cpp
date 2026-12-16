#include "platform/windows/shell_integration.h"

#include "platform/windows/win32_error.h"

#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace uf::platform {

bool shell_open(std::wstring_view path) {
    if (path.empty()) {
        return false;
    }
    const std::wstring text(path);
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", text.c_str(), nullptr, nullptr,
                                           SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

bool shell_open_as_admin(std::wstring_view path) {
    if (path.empty()) {
        return false;
    }
    std::wstring text(path);
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = text.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info) == FALSE) {
        return false;
    }
    if (info.hProcess != nullptr) {
        CloseHandle(info.hProcess);
    }
    return true;
}

bool reveal_in_explorer(std::wstring_view path) {
    if (path.empty()) {
        return false;
    }
    PIDLIST_ABSOLUTE item = nullptr;
    const HRESULT parse = SHParseDisplayName(std::wstring(path).c_str(), nullptr, &item, 0,
                                             nullptr);
    if (FAILED(parse) || item == nullptr) {
        return false;
    }
    const HRESULT result = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    CoTaskMemFree(item);
    return SUCCEEDED(result);
}

bool show_properties(std::wstring_view path) {
    if (path.empty()) {
        return false;
    }
    const std::wstring text(path);
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_INVOKEIDLIST;
    info.lpVerb = L"properties";
    info.lpFile = text.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info) != FALSE;
}

bool copy_text_to_clipboard(HWND owner, std::wstring_view text) {
    if (!OpenClipboard(owner)) {
        return false;
    }
    const bool emptied = EmptyClipboard() != FALSE;
    bool copied = false;
    if (emptied) {
        const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (memory != nullptr) {
            void* target = GlobalLock(memory);
            if (target != nullptr) {
                std::memcpy(target, text.data(), text.size() * sizeof(wchar_t));
                static_cast<wchar_t*>(target)[text.size()] = L'\0';
                GlobalUnlock(memory);
                if (SetClipboardData(CF_UNICODETEXT, memory) != nullptr) {
                    copied = true;
                    memory = nullptr;
                }
            }
            if (memory != nullptr) {
                GlobalFree(memory);
            }
        }
    }
    CloseClipboard();
    return copied;
}

} // namespace uf::platform
