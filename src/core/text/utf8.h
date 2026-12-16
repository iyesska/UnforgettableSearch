#pragma once

#include <string>
#include <string_view>

namespace uf::core {

/// UTF-8 conversions used whenever paths or tags cross the win32 / libmpv /
/// FFmpeg boundary. Invalid input yields an empty string instead of throwing.
std::string wide_to_utf8(std::wstring_view text);
std::wstring utf8_to_wide(std::string_view text);

} // namespace uf::core
