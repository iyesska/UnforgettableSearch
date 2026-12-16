#pragma once

#include <cstddef>
#include <shared_mutex>
#include <string>
#include <vector>

namespace uf::core::search {

struct AppEntry {
    std::wstring name;
    std::wstring shortcut;
    std::wstring target;
};

/// Start Menu shortcuts. Small enough to rebuild on the indexing worker; the
/// search thread takes a snapshot so it never touches the mutex twice.
class AppIndex {
public:
    void Build(const std::vector<std::wstring>& roots);
    void Clear();

    [[nodiscard]] std::vector<AppEntry> snapshot() const;
    [[nodiscard]] std::size_t size() const;

private:
    mutable std::shared_mutex mutex_;
    std::vector<AppEntry> entries_;
};

} // namespace uf::core::search
