#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace uf::ui {

/// What a UI Automation element represents. The role decides the control type,
/// the supported patterns and which properties are reported.
enum class UiaRole {
    Button,
    Toggle,
    Slider,
    TabItem,
    ListItem,
    Pane,
    Text,
    Scroll,
    Edit,
    MenuItem,
};

/// One node in the snapshot that the main window publishes to UI Automation.
/// Bounds are in physical screen pixels; keys are stable across relayouts so a
/// stale provider can never act on a different file.
struct UiaElement {
    std::wstring key;
    std::wstring name;
    std::wstring automation_id;
    std::wstring help;
    UiaRole role = UiaRole::Pane;
    RECT bounds{};
    bool enabled = true;
    bool focusable = true;
    bool has_focus = false;
    bool offscreen = false;
    bool selected = false;
    bool toggled = false;
    /// 1-based position and set size for list items; zero when not applicable.
    int position = 0;
    int size = 0;
    double value = 0.0;
    double minimum = 0.0;
    double maximum = 0.0;
    double step = 1.0;
    double large_step = 10.0;
    double scroll_percent = 0.0;
    double view_size = 100.0;
    bool scrollable = false;
    /// Value text for editable fields.
    std::wstring text;
    bool text_read_only = false;
};

/// Server-side UI Automation provider for the custom Direct2D interface. The
/// main window supplies a snapshot and the callbacks that implement Invoke,
/// Toggle and RangeValue; the provider owns the COM plumbing and lifetime.
class UiaProvider {
public:
    using Snapshot = std::function<std::vector<UiaElement>()>;
    using Invoke = std::function<void(std::wstring_view)>;
    using SetValue = std::function<void(std::wstring_view, double)>;
    using SetToggle = std::function<void(std::wstring_view, bool)>;
    using Focus = std::function<void(std::wstring_view)>;
    using SetText = std::function<void(std::wstring_view, std::wstring_view)>;

    UiaProvider();
    ~UiaProvider();

    UiaProvider(const UiaProvider&) = delete;
    UiaProvider& operator=(const UiaProvider&) = delete;

    [[nodiscard]] bool Initialize(HWND window, Snapshot snapshot, Invoke invoke,
                                  SetValue set_value, SetToggle set_toggle, Focus focus,
                                  SetText set_text = {});
    void Detach();
    [[nodiscard]] LRESULT HandleGetObject(WPARAM wparam, LPARAM lparam);

    /// Announces the current text of the live region `key` to screen readers.
    void NotifyLiveRegion(std::wstring_view key = L"status");
    /// Invalidates the published child tree after results or rows change.
    void NotifyStructureChanged();
    /// Announces that the list item `key` became the selected item.
    void NotifySelected(std::wstring_view key);

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace uf::ui
