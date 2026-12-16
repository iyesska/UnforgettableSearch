#pragma once

#include <windows.h>

#include <string>
#include <string_view>

namespace uf::platform {

/// Opens a file, folder or shortcut with its default handler.
bool shell_open(std::wstring_view path);

/// Opens an executable through the UAC elevation prompt.
bool shell_open_as_admin(std::wstring_view path);

/// Opens the containing folder and selects the item.
bool reveal_in_explorer(std::wstring_view path);

/// Shows the Windows properties sheet for the item.
bool show_properties(std::wstring_view path);

/// Copies UTF-16 text to the clipboard. The window owns the clipboard briefly.
bool copy_text_to_clipboard(HWND owner, std::wstring_view text);

} // namespace uf::platform
