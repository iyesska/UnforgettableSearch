#pragma once

#include <windows.h>

#include <string>

namespace uf::platform {

std::wstring format_win32_error(DWORD error_code);
std::wstring format_hresult(HRESULT result);

} // namespace uf::platform
