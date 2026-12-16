#pragma once

namespace uf::platform {

/// Reads the user's Windows app theme preference. Defaults to light when the
/// value is missing, matching a fresh Windows installation.
bool system_uses_light_theme();

/// True when Windows high-contrast mode is active. The app then derives its
/// palette from the current system colors instead of its own palette.
bool system_uses_high_contrast();

} // namespace uf::platform
