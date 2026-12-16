#pragma once

#include <string>
#include <string_view>

namespace uf::platform {

/// True when the current process token is elevated.
bool is_elevated();

/// Absolute path of the running executable.
std::wstring executable_path();

/// Relaunches this executable through the UAC prompt. `arguments` is appended
/// verbatim. Returns false when the user cancels or Windows rejects the launch.
bool relaunch_elevated(std::wstring_view arguments);

/// Writes or removes the per-user Run entry for this executable.
bool set_open_at_signin(bool enabled);
bool is_open_at_signin();

} // namespace uf::platform
