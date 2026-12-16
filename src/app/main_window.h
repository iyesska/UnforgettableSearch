#pragma once

#include "core/search/exclusions.h"
#include "core/search/indexer.h"
#include "core/search/search_engine.h"
#include "core/storage/settings.h"
#include "ui/accessibility/uia_provider.h"
#include "ui/components/title_bar.h"
#include "ui/rendering/renderer.h"
#include "ui/theme/theme.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace uf::app {

struct StartupOptions {
    std::wstring screenshot_path;
    int screenshot_delay_ms = 700;
    bool force_dark = false;
    bool force_light = false;
    bool force_english = false;
    bool force_spanish = false;
    bool background = false;
    std::wstring initial_query;
    float scale_override = 0.0f;
    bool open_options = false;
    bool open_context_menu = false;
};

class MainWindow {
public:
    MainWindow();
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    bool Create(HINSTANCE instance, StartupOptions options, int show_command,
                std::wstring& error);
    int Run();

private:
    enum class FocusTarget {
        Search,
        Results,
        Options,
    };

    enum class Screen {
        Search,
        Options,
    };

    enum class MenuCommand {
        None,
        OpenSelected,
        RevealSelected,
        CopySelectedPath,
        CopySelectedName,
        ExcludeSelectedFolder,
        ExcludeSelectedExtension,
        PropertiesSelected,
    };

    enum class OptionAction {
        None,
        Back,
        CycleIndex,
        Reindex,
        RestartElevated,
        ToggleExcludeHidden,
        ToggleExcludeSystem,
        ToggleShowHidden,
        AddFolder,
        RemoveFolder,
        AddPattern,
        RemovePattern,
        CommitPattern,
        CycleTheme,
        CycleLanguage,
        ToggleOnTop,
        ToggleHideOnFocus,
        ToggleSignin,
    };

    struct OptionRow {
        enum class Kind {
            Heading,
            Action,
            Toggle,
            Text,
            Edit,
        };

        Kind kind = Kind::Action;
        OptionAction action = OptionAction::None;
        std::wstring label;
        std::wstring value;
        std::wstring key;
        std::wstring help;
        int index = -1;
        bool checked = false;
        bool enabled = true;
    };

    struct MenuEntry {
        MenuCommand command = MenuCommand::None;
        std::wstring label;
        bool checked = false;
        bool enabled = true;
        bool separator = false;
        bool heading = false;
    };

    struct Row {
        bool header = false;
        std::wstring title;
        std::size_t item = 0;
    };

    struct Detail {
        bool valid = false;
        std::wstring name;
        std::wstring location;
        std::wstring kind;
        std::wstring size;
        std::wstring modified;
        std::wstring path;
        std::wstring target;
        bool folder = false;
        bool app = false;
    };

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT HandleMessage(UINT message, WPARAM wparam, LPARAM lparam);

    bool Initialize(std::wstring& error);
    void Layout();

    void Paint();
    void PaintTitleExtras();
    void PaintSearch();
    void PaintChips();
    void PaintList();
    void PaintEmptyState(D2D1_RECT_F area);
    void PaintDetail();
    void PaintStatus();
    void PaintMenu();
    void PaintOptions();
    void PaintOptionRow(const OptionRow& row, std::size_t index, D2D1_RECT_F rect);

    void DrawTrimmed(std::wstring_view text, D2D1_RECT_F rect, float size,
                     DWRITE_FONT_WEIGHT weight, D2D1_COLOR_F color,
                     DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING,
                     float vertical_padding = 0.0f);
    void DrawPathTrimmed(std::wstring_view path, D2D1_RECT_F rect, float size,
                         DWRITE_FONT_WEIGHT weight, D2D1_COLOR_F color,
                         DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING);

    [[nodiscard]] D2D1_RECT_F SearchRect() const;
    [[nodiscard]] D2D1_RECT_F ChipsRect() const;
    [[nodiscard]] D2D1_RECT_F ChipRect(std::size_t index) const;
    [[nodiscard]] D2D1_RECT_F ContentRect() const;
    [[nodiscard]] D2D1_RECT_F ListRect() const;
    [[nodiscard]] D2D1_RECT_F ListBodyRect() const;
    [[nodiscard]] D2D1_RECT_F DetailRect() const;
    [[nodiscard]] D2D1_RECT_F StatusRect() const;
    [[nodiscard]] D2D1_RECT_F ClearButtonRect() const;
    [[nodiscard]] D2D1_RECT_F GearRect() const;
    [[nodiscard]] D2D1_RECT_F MenuRect() const;
    [[nodiscard]] D2D1_RECT_F MenuRowRect(std::size_t index) const;
    [[nodiscard]] D2D1_RECT_F OptionsRect() const;
    [[nodiscard]] D2D1_RECT_F OptionsListRect() const;
    [[nodiscard]] D2D1_RECT_F OptionsBackRect() const;
    [[nodiscard]] D2D1_RECT_F OptionsRowRect(std::size_t index) const;
    [[nodiscard]] D2D1_RECT_F OptionsEditAddRect() const;
    [[nodiscard]] int OptionsHitTest(float x, float y) const;
    [[nodiscard]] float OptionRowHeight(const OptionRow& row) const;
    [[nodiscard]] int OptionsMaxScroll() const;
    [[nodiscard]] D2D1_RECT_F DetailActionRect(int index) const;
    [[nodiscard]] D2D1_RECT_F RowRect(std::size_t row) const;
    [[nodiscard]] bool DetailVisible() const;
    [[nodiscard]] float DipScale() const;

    void SetSearchText(std::wstring text);
    void ClearSearch();
    void StartSearchTimer();
    void SubmitSearch();
    void OnResults(core::search::SearchResults results);
    void RebuildRows();
    void PreserveSelection(std::wstring_view path);
    void SelectRow(int row);
    void MoveSelection(int delta);
    void EnsureSelectionVisible();

    [[nodiscard]] const core::search::SearchResultItem* SelectedItem() const;
    [[nodiscard]] std::wstring SelectedPath() const;
    void ActivateSelected(bool reveal, bool properties, bool keep_open);
    void RememberRecent(const std::wstring& path);
    void UpdateDetail();

    void HandleChar(wchar_t character);
    bool HandleKeyDown(WPARAM key);
    bool HandleEditingKey(WPARAM key, bool shift, bool control);
    void InsertText(std::wstring_view text);
    void DeleteSelection();
    void CopySelection();
    void CutSelection();
    void PasteClipboard();
    void SelectAll();
    void MoveCaret(std::size_t position, bool extend);
    [[nodiscard]] bool HasSelection() const;
    [[nodiscard]] std::size_t CaretFromPoint(float x) const;

    void ApplyTheme();
    void ApplyLanguage();
    void RefreshStatus();
    [[nodiscard]] std::wstring StatusText() const;
    [[nodiscard]] bool StatusMessageActive() const;
    [[nodiscard]] std::wstring DisplayedStatusText() const;
    [[nodiscard]] RECT UiaScreenRect(D2D1_RECT_F rect) const;
    void SaveSettings();
    [[nodiscard]] RECT RestorePlacement();
    void ClampWindowToWorkArea();
    [[nodiscard]] core::ThemeMode EffectiveTheme() const;
    [[nodiscard]] core::Language EffectiveLanguage() const;
    [[nodiscard]] bool UseDarkTheme() const;

    void ShowLauncher();
    void HideToTray();
    void ToggleLauncher();
    void AddTrayIcon();
    void RemoveTrayIcon();
    void ShowTrayMenu();
    void AddHotkey();
    void RemoveHotkey();
    void ShowStatus(std::wstring text);

    void CloseMenu();
    void BuildResultMenu();
    void OpenResultMenu(D2D1_POINT_2F anchor);
    void RunMenuCommand(MenuCommand command);
    [[nodiscard]] bool MenuHitTest(float x, float y, std::size_t& index) const;

    void OpenOptions();
    void CloseOptions();
    void RebuildOptions();
    void MoveOptionsSelection(int delta);
    void EnsureOptionsVisible();
    void InvokeOptionAction(const OptionRow& row);
    void BeginPatternEdit();
    void CommitPatternEdit();
    void CancelPatternEdit();
    bool HandleOptionsKey(WPARAM key, bool shift, bool control);
    bool HandleOptionsEditKey(WPARAM key, bool shift, bool control);
    bool AddExcludedFolder(std::wstring path);
    bool AddExcludedPattern(std::wstring pattern);
    void ApplyExclusionChange();

    void UiaInvoke(std::wstring_view key);
    void UiaFocus(std::wstring_view key);
    void UiaSetText(std::wstring_view key, std::wstring_view text);
    [[nodiscard]] int RowForUiaKey(std::wstring_view key) const;
    [[nodiscard]] std::wstring RowKey(std::size_t row) const;
    [[nodiscard]] std::vector<ui::UiaElement> UiaSnapshot();

    void StartScreenshot();
    void FinishScreenshot();
    void CaptureWindowToPng(const std::wstring& path);

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    HICON icon_ = nullptr;
    HICON tray_icon_ = nullptr;
    bool initialized_ = false;
    bool active_ = false;
    bool tray_added_ = false;
    bool hotkey_registered_ = false;
    bool quitting_ = false;
    bool maximized_ = false;
    bool screenshot_pending_ = false;
    bool tray_hint_shown_ = false;
    bool uia_ready_ = false;
    DWORD status_message_at_ = 0;
    std::uint64_t last_index_revision_ = 0;
    std::size_t last_app_count_ = 0;
    float dpi_override_ = 0.0f;
    StartupOptions options_;
    core::Settings settings_;
    std::wstring settings_path_;
    core::search::Indexer indexer_;
    std::unique_ptr<core::search::SearchEngine> search_engine_;
    core::search::IndexProgress index_status_;
    core::search::SearchResults results_;

    ui::Renderer renderer_;
    ui::Theme theme_;
    ui::TitleBar title_bar_;
    ui::UiaProvider uia_;

    std::wstring text_;
    std::size_t caret_ = 0;
    std::size_t selection_start_ = 0;
    std::size_t selection_end_ = 0;
    bool caret_visible_ = true;

    core::search::Filter filter_ = core::search::Filter::All;
    Screen screen_ = Screen::Search;

    std::vector<core::search::SearchResultItem> items_;
    std::vector<Row> rows_;
    int selected_row_ = -1;
    int hover_row_ = -1;
    int scroll_rows_ = 0;
    int wheel_remainder_ = 0;
    std::uint64_t results_generation_ = 0;

    FocusTarget focus_ = FocusTarget::Search;
    int hover_chip_ = -1;
    bool hover_clear_ = false;
    bool hover_gear_ = false;
    bool hover_options_back_ = false;
    int hover_action_ = -1;
    int pressed_action_ = -1;
    bool pressed_clear_ = false;

    bool pressed_options_back_ = false;
    bool hover_edit_add_ = false;
    bool pressed_options_add_ = false;
    std::vector<OptionRow> option_rows_;
    int option_selected_ = -1;
    int option_hover_ = -1;
    int option_pressed_ = -1;
    int options_scroll_ = 0;
    bool options_editing_ = false;
    std::wstring options_edit_text_;
    std::size_t options_edit_caret_ = 0;

    bool menu_open_ = false;
    bool menu_screenshot_pending_ = false;
    int menu_hover_ = -1;
    std::vector<MenuEntry> menu_entries_;
    D2D1_POINT_2F menu_anchor_{};
    bool menu_context_ = false;
    float menu_width_ = ui::kMenuLauncherWidth;
    float menu_row_height_ = ui::kMenuLauncherRowHeight;
    float menu_heading_height_ = ui::kMenuLauncherHeadingHeight;
    std::wstring menu_target_path_;
    std::wstring menu_target_name_;
    bool menu_target_folder_ = false;
    bool menu_target_app_ = false;
    std::wstring status_message_;

    Detail detail_;
    std::wstring detail_key_;
};

} // namespace uf::app
