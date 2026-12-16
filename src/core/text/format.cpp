#include "core/text/format.h"

#include "core/text/localization.h"

#include <algorithm>
#include <cmath>
#include <cwchar>

namespace uf::core {
namespace {

std::wstring unit_suffix(unsigned index) {
    switch (index) {
    case 0:
        return L"B";
    case 1:
        return L"KB";
    case 2:
        return L"MB";
    case 3:
        return L"GB";
    case 4:
        return L"TB";
    default:
        return L"PB";
    }
}

} // namespace

std::wstring format_file_size(std::uint64_t bytes) {
    double value = static_cast<double>(bytes);
    unsigned index = 0;
    while (value >= 1024.0 && index < 5) {
        value /= 1024.0;
        ++index;
    }

    wchar_t buffer[64]{};
    if (index == 0) {
        std::swprintf(buffer, std::size(buffer), L"%llu %s",
                      static_cast<unsigned long long>(bytes), unit_suffix(index).c_str());
    } else if (value >= 100.0) {
        std::swprintf(buffer, std::size(buffer), L"%.0f %s", value, unit_suffix(index).c_str());
    } else if (value >= 10.0) {
        std::swprintf(buffer, std::size(buffer), L"%.1f %s", value, unit_suffix(index).c_str());
    } else {
        std::swprintf(buffer, std::size(buffer), L"%.2f %s", value, unit_suffix(index).c_str());
    }
    return buffer;
}

std::wstring format_duration(double seconds) {
    if (!std::isfinite(seconds) || seconds <= 0.0) {
        return L"0:00";
    }
    const auto total = static_cast<unsigned long long>(std::floor(seconds + 0.0005));
    const unsigned long long hours = total / 3600;
    const unsigned long long minutes = (total % 3600) / 60;
    const unsigned long long secs = total % 60;

    wchar_t buffer[32]{};
    if (hours > 0) {
        std::swprintf(buffer, std::size(buffer), L"%llu:%02llu:%02llu", hours, minutes, secs);
    } else {
        std::swprintf(buffer, std::size(buffer), L"%llu:%02llu", minutes, secs);
    }
    return buffer;
}

std::wstring format_timecode(double seconds) {
    return format_duration(seconds);
}

std::wstring format_file_time(const FILETIME& time) {
    FILETIME local{};
    if (FileTimeToLocalFileTime(&time, &local) == FALSE) {
        local = time;
    }
    SYSTEMTIME system{};
    if (FileTimeToSystemTime(&local, &system) == FALSE) {
        return {};
    }
    wchar_t buffer[80]{};
    const int length = GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &system, nullptr,
                                      buffer, static_cast<int>(std::size(buffer)));
    std::wstring result;
    if (length > 1) {
        result.assign(buffer, static_cast<std::size_t>(length - 1));
        result += L", ";
    }
    wchar_t time_buffer[40]{};
    const int time_length = GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &system, nullptr,
                                           time_buffer, static_cast<int>(std::size(time_buffer)));
    if (time_length > 1) {
        result.append(time_buffer, static_cast<std::size_t>(time_length - 1));
    }
    return result;
}

std::wstring format_relative_time(const FILETIME& time) {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER current{};
    current.LowPart = now.dwLowDateTime;
    current.HighPart = now.dwHighDateTime;
    ULARGE_INTEGER then{};
    then.LowPart = time.dwLowDateTime;
    then.HighPart = time.dwHighDateTime;
    if (then.QuadPart >= current.QuadPart) {
        return tr(L"Today");
    }
    const unsigned long long elapsed_100ns = current.QuadPart - then.QuadPart;
    const unsigned long long seconds = elapsed_100ns / 10000000ull;
    const unsigned long long days = seconds / 86400ull;
    if (days == 0) {
        const unsigned long long hours = seconds / 3600ull;
        if (hours == 0) {
            const unsigned long long minutes = seconds / 60ull;
            if (minutes < 1) {
                return tr(L"Today");
            }
            return tr(L"{} min ago", { std::to_wstring(minutes) });
        }
        return tr(L"{} h ago", { std::to_wstring(hours) });
    }
    if (days == 1) {
        return tr(L"Yesterday");
    }
    if (days < 30) {
        return tr(L"{} days ago", { std::to_wstring(days) });
    }
    return format_file_time(time);
}

std::wstring shorten_path(std::wstring_view path, std::size_t max_characters) {
    if (path.size() <= max_characters || max_characters == 0) {
        return std::wstring(path);
    }
    const std::size_t slash = path.find_last_of(L"\\/");
    const std::wstring name =
        slash == std::wstring_view::npos ? std::wstring(path) : std::wstring(path.substr(slash));
    if (name.size() + 2 >= max_characters) {
        return L"…" + std::wstring(name.substr(name.size() - (max_characters - 1)));
    }
    const std::size_t head = max_characters - name.size() - 1;
    return std::wstring(path.substr(0, head)) + L"…" + name;
}

std::wstring format_decimal(double value, int decimals) {
    wchar_t format[16]{};
    std::swprintf(format, std::size(format), L"%%.%df", std::clamp(decimals, 0, 6));
    wchar_t buffer[64]{};
    std::swprintf(buffer, std::size(buffer), format, value);
    return buffer;
}

} // namespace uf::core
