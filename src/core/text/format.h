#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace uf::core {

/// "12.4 MB" using binary units and the Windows convention.
[[nodiscard]] std::wstring format_file_size(std::uint64_t bytes);

/// `m:ss` below one hour and `h:mm:ss` above it.
[[nodiscard]] std::wstring format_duration(double seconds);
[[nodiscard]] std::wstring format_timecode(double seconds);

/// Local date and time from a file timestamp.
[[nodiscard]] std::wstring format_file_time(const FILETIME& time);

/// "just now", "3 min ago", "2 h ago", "5 days ago".
[[nodiscard]] std::wstring format_relative_time(const FILETIME& time);

/// Shortens a path from the left with an ellipsis, keeping the file name.
[[nodiscard]] std::wstring shorten_path(std::wstring_view path, std::size_t max_characters);

/// One-decimal number with a fixed culture-independent dot.
[[nodiscard]] std::wstring format_decimal(double value, int decimals);

} // namespace uf::core
