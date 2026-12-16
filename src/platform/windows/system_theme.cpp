#include "platform/windows/system_theme.h"

#include <windows.h>

namespace uf::platform {
namespace {

bool read_dword(const wchar_t* value_name, DWORD& value) {
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,
                                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                        value_name, RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS;
}

} // namespace

bool system_uses_light_theme() {
    DWORD apps_use_light = 1;
    if (read_dword(L"AppsUseLightTheme", apps_use_light)) {
        return apps_use_light != 0;
    }
    DWORD system_uses_light = 1;
    if (read_dword(L"SystemUsesLightTheme", system_uses_light)) {
        return system_uses_light != 0;
    }
    return true;
}

bool system_uses_high_contrast() {
    HIGHCONTRASTW settings{};
    settings.cbSize = sizeof(settings);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(settings), &settings, 0) == FALSE) {
        return false;
    }
    return (settings.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

} // namespace uf::platform
