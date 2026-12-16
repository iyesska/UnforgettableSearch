#include "app/main_window.h"

#include "app/app_resources.h"
#include "core/search/exclusions.h"
#include "core/search/folder_index.h"
#include "core/text/format.h"
#include "core/text/localization.h"
#include "platform/windows/app_runtime.h"
#include "platform/windows/shell_integration.h"
#include "platform/windows/system_theme.h"
#include "platform/windows/win32_error.h"
#include "ui/rendering/icons.h"
#include "ui/rendering/surfaces.h"
#include "ui/ui_geometry.h"

#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <uiautomation.h>
#include <wincodec.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <memory>
#include <numeric>
#include <unordered_set>
#include <utility>
#include <vector>

#ifndef US_VERSION
#define US_VERSION L"0.1.0"
#endif

using Microsoft::WRL::ComPtr;
using uf::core::search::Filter;
using uf::core::search::SearchResultItem;
using uf::core::search::SearchResults;

namespace uf::app {
namespace {

constexpr wchar_t kWindowClass[] = L"UnforgettableSearch.Launcher";
constexpr wchar_t kWindowTitle[] = L"Unforgettable Search";

constexpr UINT kResultsMessage = WM_APP + 1;
constexpr UINT kShowMessage = WM_APP + 2;
constexpr UINT kTrayMessage = WM_APP + 3;
constexpr UINT kUiMenuCommandMessage = WM_APP + 4;

constexpr UINT_PTR kSearchTimer = 1;
constexpr UINT_PTR kStatusTimer = 2;
constexpr UINT_PTR kCaretTimer = 3;
constexpr UINT_PTR kScreenshotTimer = 4;
constexpr UINT_PTR kHideTimer = 5;

constexpr UINT kHotkeyId = 1;
constexpr UINT kTrayId = 1;
constexpr UINT kMenuShow = 1;
constexpr UINT kMenuReindex = 2;
constexpr UINT kMenuExit = 3;

constexpr float kChipTextSize = 10.0f;
constexpr float kRowNameSize = 12.5f;
constexpr float kRowLocationSize = 10.0f;
constexpr float kDetailLabelSize = 9.0f;
constexpr float kDetailValueSize = 10.5f;
constexpr float kStatusSize = 9.5f;
constexpr int kResultLimit = 400;

std::wstring file_name_of(const std::wstring& path) {
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring parent_of(const std::wstring& path) {
    const std::size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        return {};
    }
    if (slash == 2 && path.size() > 2 && path[1] == L':') {
        return path.substr(0, 3);
    }
    return path.substr(0, slash);
}

std::uint64_t item_identity(const std::wstring& path) {
    std::uint64_t hash = 1469598103934665603ull;
    for (wchar_t character : path) {
        hash ^= static_cast<std::uint64_t>(character);
        hash *= 1099511628211ull;
    }
    return hash;
}

std::wstring number_text(std::uint64_t value) {
    wchar_t separator[8]{};
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_STHOUSAND, separator,
                        static_cast<int>(std::size(separator))) <= 0) {
        lstrcpynW(separator, L",", static_cast<int>(std::size(separator)));
    }
    const std::wstring grouping(separator);
    std::wstring digits = std::to_wstring(value);
    for (std::size_t index = digits.size(); index > 3; index -= 3) {
        digits.insert(index - 3, grouping);
    }
    return digits;
}

std::wstring item_count_text(std::uint64_t count) {
    if (count == 1) {
        return core::tr(L"1 item");
    }
    return core::tr(L"{} items", { number_text(count) });
}

std::wstring matches_text(std::uint64_t count) {
    if (count == 1) {
        return core::tr(L"1 match");
    }
    return core::tr(L"{} matches", { number_text(count) });
}

std::wstring milliseconds_text(double value) {
    return core::tr(L"{} ms", { core::format_decimal(value, 1) });
}

bool same_text(std::wstring_view left, std::wstring_view right) {
    return CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(),
                                static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}

std::wstring trim_copy(std::wstring_view text) {
    while (!text.empty() && std::iswspace(text.front()) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::iswspace(text.back()) != 0) {
        text.remove_suffix(1);
    }
    return std::wstring(text);
}

std::wstring clean_folder_path(std::wstring_view path) {
    std::wstring text = trim_copy(path);
    if (text.size() >= 2 &&
        ((text.front() == L'"' && text.back() == L'"') ||
         (text.front() == L'\'' && text.back() == L'\''))) {
        text = text.substr(1, text.size() - 2);
    }
    for (wchar_t& character : text) {
        if (character == L'/') {
            character = L'\\';
        }
    }
    if (text.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        text = L"\\\\" + text.substr(8);
    } else if (text.rfind(L"\\\\?\\", 0) == 0) {
        text = text.substr(4);
    }
    while (text.size() > 3 && text.back() == L'\\') {
        text.pop_back();
    }
    return text;
}

std::wstring extension_of(std::wstring_view name) {
    const std::size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring_view::npos || dot == 0 || dot + 1 >= name.size()) {
        return {};
    }
    std::wstring extension(name.substr(dot + 1));
    for (wchar_t& character : extension) {
        character = static_cast<wchar_t>(std::towlower(character));
    }
    if (extension.size() > 24) {
        return {};
    }
    for (wchar_t character : extension) {
        if (character == L'*' || character == L'?' || character == L'\\' || character == L'/') {
            return {};
        }
    }
    return extension;
}

std::wstring index_mode_label(core::IndexMode mode) {
    switch (mode) {
    case core::IndexMode::Mft:
        return core::tr(L"MFT index");
    case core::IndexMode::Folders:
        return core::tr(L"Folder index");
    case core::IndexMode::Auto:
    default:
        return core::tr(L"Automatic");
    }
}

std::wstring theme_mode_label(core::ThemeMode mode) {
    switch (mode) {
    case core::ThemeMode::Dark:
        return core::tr(L"Dark theme");
    case core::ThemeMode::Light:
        return core::tr(L"Light theme");
    case core::ThemeMode::System:
    default:
        return core::tr(L"Follow system");
    }
}

std::wstring language_mode_label(core::Language language) {
    switch (language) {
    case core::Language::English:
        return L"English";
    case core::Language::Spanish:
        return L"Espa\u00f1ol";
    case core::Language::System:
    default:
        return core::tr(L"System");
    }
}

D2D1_RECT_F option_remove_rect(D2D1_RECT_F row_rect) {
    const float size = 26.0f;
    const float top = row_rect.top + (ui::rect_height(row_rect) - size) * 0.5f;
    return D2D1::RectF(row_rect.right - 10.0f - size, top, row_rect.right - 10.0f, top + size);
}

std::wstring phase_text(uf::core::search::IndexProgress::Phase phase) {
    using Phase = uf::core::search::IndexProgress::Phase;
    switch (phase) {
    case Phase::LoadingCache:
        return core::tr(L"Loading the saved index…");
    case Phase::ReadingMft:
        return core::tr(L"Reading the MFT…");
    case Phase::ReadingFolders:
        return core::tr(L"Reading folders…");
    case Phase::CatchingUp:
        return core::tr(L"Refreshing the index…");
    case Phase::Ready:
        return core::tr(L"Ready");
    case Phase::Error:
        return core::tr(L"The index could not be built.");
    case Phase::WaitingForElevation:
        return core::tr(L"Administrator access required");
    case Phase::Idle:
    default:
        return core::tr(L"Indexing…");
    }
}

bool progress_changed(const uf::core::search::IndexProgress& left,
                      const uf::core::search::IndexProgress& right) {
    return left.phase != right.phase || left.source != right.source ||
           left.files != right.files || left.folders != right.folders ||
           left.apps != right.apps || left.volumes != right.volumes ||
           left.detail != right.detail || left.elevated != right.elevated;
}

D2D1_POINT_2F client_point(HWND window, LPARAM lparam, float scale) {
    (void)window;
    // Mouse message coordinates are already relative to the client area.
    const POINT point{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
    return D2D1::Point2F(static_cast<float>(point.x) / scale,
                         static_cast<float>(point.y) / scale);
}

} // namespace

MainWindow::MainWindow()
    : settings_path_(core::default_settings_path()),
      indexer_(core::default_index_dir() + L"\\files.usidx") {}

MainWindow::~MainWindow() {
    if (window_ != nullptr) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
}

bool MainWindow::Create(HINSTANCE instance, StartupOptions options, int show_command,
                        std::wstring& error) {
    instance_ = instance;
    options_ = std::move(options);
    if (options_.scale_override > 0.0f) {
        dpi_override_ = 96.0f * options_.scale_override;
    }
    settings_ = core::load_settings(settings_path_);
    settings_.open_at_signin = platform::is_open_at_signin();
    ApplyLanguage();

    icon_ = static_cast<HICON>(
        LoadImageW(instance_, MAKEINTRESOURCEW(IDI_UNFORGETTABLESEARCH_ICON), IMAGE_ICON,
                   0, 0, LR_DEFAULTSIZE | LR_SHARED));
    if (icon_ == nullptr) {
        icon_ = LoadIconW(nullptr, IDI_APPLICATION);
    }
    tray_icon_ = static_cast<HICON>(
        LoadImageW(instance_, MAKEINTRESOURCEW(IDI_UNFORGETTABLESEARCH_ICON), IMAGE_ICON,
                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                   LR_SHARED));
    if (tray_icon_ == nullptr) {
        tray_icon_ = icon_;
    }

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_DBLCLKS;
    window_class.lpfnWndProc = MainWindow::WindowProc;
    window_class.hInstance = instance_;
    window_class.hIcon = icon_;
    window_class.hIconSm = tray_icon_;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.lpszClassName = kWindowClass;
    if (RegisterClassExW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        error = core::tr(L"The window class could not be registered ({}).",
                         { platform::format_win32_error(GetLastError()) });
        return false;
    }

    RECT placement = RestorePlacement();
    const DWORD style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU;
    DWORD extended = WS_EX_APPWINDOW;
    if (settings_.always_on_top) {
        extended |= WS_EX_TOPMOST;
    }
    window_ = CreateWindowExW(extended, kWindowClass, kWindowTitle, style, placement.left,
                              placement.top, placement.right - placement.left,
                              placement.bottom - placement.top, nullptr, nullptr, instance_,
                              this);
    if (window_ == nullptr) {
        error = core::tr(L"The main window could not be created ({}).",
                         { platform::format_win32_error(GetLastError()) });
        return false;
    }

    if (!Initialize(error)) {
        DestroyWindow(window_);
        window_ = nullptr;
        return false;
    }

    const bool start_hidden = options_.background;
    if (!start_hidden) {
        ShowWindow(window_, show_command == SW_HIDE ? SW_SHOWNORMAL : show_command);
        SetForegroundWindow(window_);
        SetFocus(window_);
        active_ = true;
    }
    if (!options_.screenshot_path.empty()) {
        StartScreenshot();
    } else if (!start_hidden) {
        UpdateWindow(window_);
    }
    return true;
}

bool MainWindow::Initialize(std::wstring& error) {
    if (!renderer_.Initialize(window_, error)) {
        return false;
    }
    if (dpi_override_ > 0.0f) {
        RECT client{};
        GetClientRect(window_, &client);
        renderer_.Resize(static_cast<UINT>(client.right - client.left),
                         static_cast<UINT>(client.bottom - client.top), dpi_override_);
    }
    title_bar_.Layout(D2D1::RectF(0.0f, 0.0f, renderer_.width(), ui::kTitleBarHeight));
    title_bar_.SetCallbacks(ui::TitleBar::Callbacks{
        [this] { HideToTray(); },
        [this] {
            ShowWindow(window_, IsZoomed(window_) != FALSE ? SW_RESTORE : SW_MAXIMIZE);
            maximized_ = IsZoomed(window_) != FALSE;
            InvalidateRect(window_, nullptr, FALSE);
        },
        [this] { HideToTray(); },
    });

    ApplyTheme();
    index_status_ = indexer_.status();

    indexer_.Start(settings_);
    search_engine_ = std::make_unique<core::search::SearchEngine>(indexer_.index(),
                                                                 indexer_.apps());
    search_engine_->Start(window_, kResultsMessage);

    uia_ready_ = uia_.Initialize(
        window_, [this] { return UiaSnapshot(); }, [this](std::wstring_view key) { UiaInvoke(key); },
        [](std::wstring_view, double) {},
        [this](std::wstring_view key, bool) { UiaInvoke(key); },
        [this](std::wstring_view key) { UiaFocus(key); },
        [this](std::wstring_view key, std::wstring_view text) { UiaSetText(key, text); });

    AddHotkey();
    AddTrayIcon();
    SetTimer(window_, kStatusTimer, 400, nullptr);
    SetTimer(window_, kCaretTimer, 530, nullptr);

    initialized_ = true;
    if (!options_.initial_query.empty()) {
        text_ = options_.initial_query;
        caret_ = text_.size();
        selection_start_ = selection_end_ = caret_;
        SubmitSearch();
    }
    RebuildRows();
    if (options_.open_options) {
        OpenOptions();
    }
    if (options_.open_context_menu) {
        menu_screenshot_pending_ = true;
        for (std::size_t index = 0; index < rows_.size(); ++index) {
            if (!rows_[index].header) {
                menu_screenshot_pending_ = false;
                SelectRow(static_cast<int>(index));
                const D2D1_RECT_F rect = RowRect(index);
                OpenResultMenu(D2D1::Point2F(rect.left + 64.0f, rect.bottom - 4.0f));
                break;
            }
        }
    }
    return true;
}

int MainWindow::Run() {
    MSG message{};
    int result = 0;
    while ((result = GetMessageW(&message, nullptr, 0, 0)) != 0) {
        if (result == -1) {
            return 1;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

LRESULT CALLBACK MainWindow::WindowProc(HWND window, UINT message, WPARAM wparam,
                                        LPARAM lparam) {
    MainWindow* self =
        reinterpret_cast<MainWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        self = static_cast<MainWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self != nullptr) {
            self->window_ = window;
        }
    }
    if (self != nullptr) {
        return self->HandleMessage(message, wparam, lparam);
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT MainWindow::HandleMessage(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_NCCALCSIZE:
        if (wparam != FALSE) {
            auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lparam);
            if (params == nullptr) {
                return 0;
            }
            if (IsZoomed(window_) != FALSE) {
                MONITORINFO monitor{};
                monitor.cbSize = sizeof(monitor);
                if (GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST),
                                    &monitor) != FALSE) {
                    params->rgrc[0] = monitor.rcWork;
                }
            }
            return 0;
        }
        return DefWindowProcW(window_, message, wparam, lparam);

    case WM_NCHITTEST: {
        POINT screen{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
        RECT window_rect{};
        GetWindowRect(window_, &window_rect);
        const UINT dpi = GetDpiForWindow(window_);
        const int frame = std::max(
            4, GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
                   GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi));
        const int width = window_rect.right - window_rect.left;
        const int height = window_rect.bottom - window_rect.top;
        const int x = screen.x - window_rect.left;
        const int y = screen.y - window_rect.top;
        const bool left = x < frame;
        const bool right = x >= width - frame;
        const bool top = y < frame;
        const bool bottom = y >= height - frame;
        if (IsZoomed(window_) == FALSE) {
            if (top && left) {
                return HTTOPLEFT;
            }
            if (top && right) {
                return HTTOPRIGHT;
            }
            if (bottom && left) {
                return HTBOTTOMLEFT;
            }
            if (bottom && right) {
                return HTBOTTOMRIGHT;
            }
            if (left) {
                return HTLEFT;
            }
            if (right) {
                return HTRIGHT;
            }
            if (top) {
                return HTTOP;
            }
            if (bottom) {
                return HTBOTTOM;
            }
        }

        POINT client = screen;
        ScreenToClient(window_, &client);
        const float scale = DipScale();
        const D2D1_POINT_2F point = D2D1::Point2F(static_cast<float>(client.x) / scale,
                                                   static_cast<float>(client.y) / scale);
        if (ui::contains(GearRect(), point)) {
            return HTCLIENT;
        }
        if (ui::contains(title_bar_.maximize_rect(), point)) {
            return HTMAXBUTTON;
        }
        if (title_bar_.IsCaptionPoint(point.x, point.y)) {
            return HTCAPTION;
        }
        return HTCLIENT;
    }

    case WM_NCLBUTTONDOWN:
        if (wparam == HTMAXBUTTON) {
            ShowWindow(window_, IsZoomed(window_) != FALSE ? SW_RESTORE : SW_MAXIMIZE);
            return 0;
        }
        return DefWindowProcW(window_, message, wparam, lparam);

    case WM_NCRBUTTONUP:
        if (wparam == HTCAPTION) {
            HMENU menu = GetSystemMenu(window_, FALSE);
            if (menu != nullptr) {
                const int command = TrackPopupMenu(
                    menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, GET_X_LPARAM(lparam),
                    GET_Y_LPARAM(lparam), 0, window_, nullptr);
                if (command != 0) {
                    PostMessageW(window_, WM_SYSCOMMAND, static_cast<WPARAM>(command), 0);
                }
            }
            return 0;
        }
        return DefWindowProcW(window_, message, wparam, lparam);

    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
        UINT dpi = GetDpiForWindow(window_);
        if (dpi == 0) {
            dpi = 96;
        }
        info->ptMinTrackSize.x = MulDiv(static_cast<int>(ui::kLauncherMinWidth),
                                        static_cast<int>(dpi), 96);
        info->ptMinTrackSize.y = MulDiv(static_cast<int>(ui::kLauncherMinHeight),
                                        static_cast<int>(dpi), 96);
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor) !=
            FALSE) {
            info->ptMaxPosition.x = monitor.rcWork.left - monitor.rcMonitor.left;
            info->ptMaxPosition.y = monitor.rcWork.top - monitor.rcMonitor.top;
            info->ptMaxSize.x = monitor.rcWork.right - monitor.rcWork.left;
            info->ptMaxSize.y = monitor.rcWork.bottom - monitor.rcWork.top;
        }
        return 0;
    }

    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED && initialized_) {
            maximized_ = wparam == SIZE_MAXIMIZED;
            UINT dpi = dpi_override_ > 0.0f ? static_cast<UINT>(dpi_override_)
                                            : GetDpiForWindow(window_);
            if (dpi == 0) {
                dpi = 96;
            }
            renderer_.Resize(LOWORD(lparam), HIWORD(lparam), static_cast<float>(dpi));
            Layout();
            InvalidateRect(window_, nullptr, FALSE);
        }
        return 0;

    case WM_DPICHANGED: {
        const auto* suggested = reinterpret_cast<const RECT*>(lparam);
        if (suggested != nullptr) {
            SetWindowPos(window_, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(window_, &paint);
        if (initialized_) {
            Paint();
        }
        EndPaint(window_, &paint);
        return 0;
    }

    case WM_ACTIVATE: {
        const bool was_active = active_;
        active_ = LOWORD(wparam) != WA_INACTIVE;
        if (!active_) {
            CloseMenu();
            title_bar_.OnMouseLeave();
            hover_row_ = -1;
            hover_chip_ = -1;
            hover_clear_ = false;
            hover_gear_ = false;
            hover_action_ = -1;
            hover_options_back_ = false;
            hover_edit_add_ = false;
            option_hover_ = -1;
            pressed_options_back_ = false;
            pressed_options_add_ = false;
            option_pressed_ = -1;
            if (settings_.hide_on_focus_loss && !screenshot_pending_ && IsWindowVisible(window_)) {
                SetTimer(window_, kHideTimer, 160, nullptr);
            }
        } else {
            KillTimer(window_, kHideTimer);
            caret_visible_ = true;
        }
        if (was_active != active_) {
            InvalidateRect(window_, nullptr, FALSE);
        }
        return 0;
    }

    case WM_SETTINGCHANGE: {
        const bool high_contrast_changed =
            platform::system_uses_high_contrast() != theme_.high_contrast;
        if (high_contrast_changed ||
            (EffectiveTheme() == core::ThemeMode::System &&
             (lparam == 0 ||
              wcscmp(reinterpret_cast<LPCWSTR>(lparam), L"ImmersiveColorSet") == 0))) {
            ApplyTheme();
        }
        if (EffectiveLanguage() == core::Language::System) {
            ApplyLanguage();
        }
        return 0;
    }

    case WM_THEMECHANGED:
        ApplyTheme();
        return 0;

    case WM_MOUSEMOVE: {
        const D2D1_POINT_2F point = client_point(window_, lparam, DipScale());
        bool changed = false;
        if (title_bar_.OnMouseMove(point.x, point.y)) {
            changed = true;
        }
        if (screen_ == Screen::Options) {
            const bool back = ui::contains(OptionsBackRect(), point);
            if (back != hover_options_back_) {
                hover_options_back_ = back;
                changed = true;
            }
            const int row = OptionsHitTest(point.x, point.y);
            if (row != option_hover_) {
                option_hover_ = row;
                changed = true;
            }
            bool add = false;
            if (row >= 0 && static_cast<std::size_t>(row) < option_rows_.size() &&
                option_rows_[static_cast<std::size_t>(row)].kind == OptionRow::Kind::Edit) {
                add = ui::contains(OptionsEditAddRect(), point);
            }
            if (add != hover_edit_add_) {
                hover_edit_add_ = add;
                changed = true;
            }
            if (changed) {
                InvalidateRect(window_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE;
            track.hwndTrack = window_;
            TrackMouseEvent(&track);
            return 0;
        }
        const bool gear = ui::contains(GearRect(), point);
        if (gear != hover_gear_) {
            hover_gear_ = gear;
            changed = true;
        }
        const bool clear = !text_.empty() && ui::contains(ClearButtonRect(), point);
        if (clear != hover_clear_) {
            hover_clear_ = clear;
            changed = true;
        }
        int chip = -1;
        for (std::size_t index = 0; index < 4; ++index) {
            if (ui::contains(ChipRect(index), point)) {
                chip = static_cast<int>(index);
                break;
            }
        }
        if (chip != hover_chip_) {
            hover_chip_ = chip;
            changed = true;
        }
        int row = -1;
        const D2D1_RECT_F body = ListBodyRect();
        if (ui::contains(body, point)) {
            const int local = static_cast<int>((point.y - body.top) / ui::kRowHeight);
            const int candidate = scroll_rows_ + local;
            if (candidate >= 0 && static_cast<std::size_t>(candidate) < rows_.size() &&
                !rows_[static_cast<std::size_t>(candidate)].header) {
                row = candidate;
            }
        }
        if (row != hover_row_) {
            hover_row_ = row;
            changed = true;
        }
        int action = -1;
        if (detail_.valid && DetailVisible()) {
            for (int index = 0; index < 3; ++index) {
                if (ui::contains(DetailActionRect(index), point)) {
                    action = index;
                    break;
                }
            }
        }
        if (action != hover_action_) {
            hover_action_ = action;
            changed = true;
        }
        if (menu_open_) {
            std::size_t index = 0;
            const int hover = MenuHitTest(point.x, point.y, index) ? static_cast<int>(index) : -1;
            if (hover != menu_hover_) {
                menu_hover_ = hover;
                changed = true;
            }
        }
        if (changed) {
            InvalidateRect(window_, nullptr, FALSE);
        }
        TRACKMOUSEEVENT track{};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = window_;
        TrackMouseEvent(&track);
        return 0;
    }

    case WM_MOUSELEAVE:
        title_bar_.OnMouseLeave();
        hover_row_ = -1;
        hover_chip_ = -1;
        hover_clear_ = false;
        hover_gear_ = false;
        hover_action_ = -1;
        hover_options_back_ = false;
        hover_edit_add_ = false;
        option_hover_ = -1;
        InvalidateRect(window_, nullptr, FALSE);
        return 0;

    case WM_CAPTURECHANGED:
        if (pressed_clear_ || pressed_action_ >= 0 || pressed_options_back_ ||
            pressed_options_add_ || option_pressed_ >= 0) {
            pressed_clear_ = false;
            pressed_action_ = -1;
            pressed_options_back_ = false;
            pressed_options_add_ = false;
            option_pressed_ = -1;
            InvalidateRect(window_, nullptr, FALSE);
        }
        return 0;

    case WM_LBUTTONDOWN: {
        const D2D1_POINT_2F point = client_point(window_, lparam, DipScale());
        SetFocus(window_);
        if (menu_open_) {
            std::size_t index = 0;
            if (!MenuHitTest(point.x, point.y, index)) {
                CloseMenu();
            }
            return 0;
        }
        if (title_bar_.OnMouseDown(point.x, point.y)) {
            return 0;
        }
        if (screen_ == Screen::Options) {
            if (ui::contains(GearRect(), point)) {
                CloseOptions();
                return 0;
            }
            if (ui::contains(OptionsBackRect(), point)) {
                pressed_options_back_ = true;
                SetCapture(window_);
                InvalidateRect(window_, nullptr, FALSE);
                return 0;
            }
            const int row_index = OptionsHitTest(point.x, point.y);
            if (row_index >= 0 && static_cast<std::size_t>(row_index) < option_rows_.size()) {
                const OptionRow& row = option_rows_[static_cast<std::size_t>(row_index)];
                focus_ = FocusTarget::Options;
                if (row.kind == OptionRow::Kind::Edit) {
                    option_selected_ = row_index;
                    if (ui::contains(OptionsEditAddRect(), point)) {
                        if (!core::search::normalize_exclusion_pattern(options_edit_text_).empty()) {
                            pressed_options_add_ = true;
                            option_pressed_ = row_index;
                            SetCapture(window_);
                            InvalidateRect(window_, nullptr, FALSE);
                        }
                    } else if (row.enabled) {
                        BeginPatternEdit();
                    }
                    InvalidateRect(window_, nullptr, FALSE);
                    return 0;
                }
                if (options_editing_) {
                    CancelPatternEdit();
                }
                if (row.enabled && row.action != OptionAction::None) {
                    option_selected_ = row_index;
                    const bool remove_action = row.action == OptionAction::RemoveFolder ||
                                               row.action == OptionAction::RemovePattern;
                    if (!remove_action ||
                        ui::contains(option_remove_rect(OptionsRowRect(
                                         static_cast<std::size_t>(row_index))),
                                     point)) {
                        option_pressed_ = row_index;
                        SetCapture(window_);
                    }
                    InvalidateRect(window_, nullptr, FALSE);
                    return 0;
                }
            }
            if (options_editing_) {
                CancelPatternEdit();
            }
            focus_ = FocusTarget::Options;
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        if (ui::contains(GearRect(), point)) {
            OpenOptions();
            return 0;
        }
        if (ui::contains(SearchRect(), point)) {
            focus_ = FocusTarget::Search;
            caret_visible_ = true;
            MoveCaret(CaretFromPoint(point.x), false);
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        if (!text_.empty() && ui::contains(ClearButtonRect(), point)) {
            pressed_clear_ = true;
            SetCapture(window_);
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        for (std::size_t index = 0; index < 4; ++index) {
            if (ui::contains(ChipRect(index), point)) {
                filter_ = static_cast<Filter>(index);
                focus_ = FocusTarget::Search;
                if (text_.empty()) {
                    RebuildRows();
                } else {
                    SubmitSearch();
                }
                InvalidateRect(window_, nullptr, FALSE);
                return 0;
            }
        }
        if (detail_.valid && DetailVisible()) {
            for (int index = 0; index < 3; ++index) {
                if (ui::contains(DetailActionRect(index), point)) {
                    pressed_action_ = index;
                    SetCapture(window_);
                    return 0;
                }
            }
        }
        const D2D1_RECT_F body = ListBodyRect();
        if (ui::contains(body, point)) {
            const int local = static_cast<int>((point.y - body.top) / ui::kRowHeight);
            const int candidate = scroll_rows_ + local;
            if (candidate >= 0 && static_cast<std::size_t>(candidate) < rows_.size() &&
                !rows_[static_cast<std::size_t>(candidate)].header) {
                focus_ = FocusTarget::Results;
                SelectRow(candidate);
                return 0;
            }
        }
        focus_ = FocusTarget::Search;
        return 0;
    }

    case WM_LBUTTONUP: {
        const D2D1_POINT_2F point = client_point(window_, lparam, DipScale());
        const bool was_clear = pressed_clear_;
        const int was_action = pressed_action_;
        const bool was_options_back = pressed_options_back_;
        const bool was_options_add = pressed_options_add_;
        const int was_option = option_pressed_;
        if (GetCapture() == window_) {
            ReleaseCapture();
        }
        if (title_bar_.OnMouseUp(point.x, point.y)) {
            return 0;
        }
        if (was_options_back) {
            pressed_options_back_ = false;
            if (ui::contains(OptionsBackRect(), point)) {
                CloseOptions();
            }
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        if (was_options_add || was_option >= 0) {
            pressed_options_add_ = false;
            option_pressed_ = -1;
            if (was_options_add) {
                if (was_option >= 0 &&
                    static_cast<std::size_t>(was_option) < option_rows_.size() &&
                    option_rows_[static_cast<std::size_t>(was_option)].kind ==
                        OptionRow::Kind::Edit &&
                    ui::contains(OptionsEditAddRect(), point)) {
                    CommitPatternEdit();
                }
                InvalidateRect(window_, nullptr, FALSE);
                return 0;
            }
            if (was_option >= 0 && static_cast<std::size_t>(was_option) < option_rows_.size()) {
                const OptionRow row = option_rows_[static_cast<std::size_t>(was_option)];
                if (OptionsHitTest(point.x, point.y) == was_option) {
                    if (row.action == OptionAction::RemoveFolder ||
                        row.action == OptionAction::RemovePattern) {
                        if (ui::contains(option_remove_rect(
                                             OptionsRowRect(static_cast<std::size_t>(was_option))),
                                         point)) {
                            InvokeOptionAction(row);
                        }
                    } else if (row.action != OptionAction::None) {
                        InvokeOptionAction(row);
                    }
                }
            }
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        if (was_clear) {
            pressed_clear_ = false;
            if (!text_.empty() && ui::contains(ClearButtonRect(), point)) {
                ClearSearch();
            }
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        if (was_action >= 0) {
            pressed_action_ = -1;
            if (was_action == hover_action_) {
                ActivateSelected(was_action == 1, was_action == 2, true);
            }
            return 0;
        }
        if (menu_open_) {
            std::size_t index = 0;
            if (MenuHitTest(point.x, point.y, index)) {
                const MenuCommand command = menu_entries_[index].command;
                CloseMenu();
                RunMenuCommand(command);
            }
            return 0;
        }
        return 0;
    }

    case WM_LBUTTONDBLCLK: {
        if (screen_ == Screen::Options) {
            return 0;
        }
        const D2D1_POINT_2F point = client_point(window_, lparam, DipScale());
        if (ui::contains(SearchRect(), point)) {
            SelectAll();
            return 0;
        }
        const D2D1_RECT_F body = ListBodyRect();
        if (ui::contains(body, point)) {
            const int local = static_cast<int>((point.y - body.top) / ui::kRowHeight);
            const int candidate = scroll_rows_ + local;
            if (candidate >= 0 && static_cast<std::size_t>(candidate) < rows_.size() &&
                !rows_[static_cast<std::size_t>(candidate)].header) {
                SelectRow(candidate);
                ActivateSelected(false, false, false);
            }
        }
        return 0;
    }

    case WM_RBUTTONUP: {
        const D2D1_POINT_2F point = client_point(window_, lparam, DipScale());
        if (menu_open_) {
            CloseMenu();
            return 0;
        }
        if (screen_ != Screen::Search) {
            return 0;
        }
        const D2D1_RECT_F body = ListBodyRect();
        if (ui::contains(body, point)) {
            const int local = static_cast<int>((point.y - body.top) / ui::kRowHeight);
            const int candidate = scroll_rows_ + local;
            if (candidate >= 0 && static_cast<std::size_t>(candidate) < rows_.size() &&
                !rows_[static_cast<std::size_t>(candidate)].header) {
                focus_ = FocusTarget::Results;
                SelectRow(candidate);
                OpenResultMenu(D2D1::Point2F(point.x + 4.0f, point.y + 4.0f));
            }
        }
        return 0;
    }

    case WM_MOUSEWHEEL: {
        if (menu_open_) {
            return 0;
        }
        if (screen_ == Screen::Options) {
            wheel_remainder_ += GET_WHEEL_DELTA_WPARAM(wparam);
            const int lines = wheel_remainder_ / WHEEL_DELTA;
            wheel_remainder_ -= lines * WHEEL_DELTA;
            if (lines == 0) {
                return 0;
            }
            const int step = static_cast<int>(ui::kOptionsRowHeight) * 3;
            options_scroll_ = std::clamp(options_scroll_ - lines * step, 0, OptionsMaxScroll());
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        if (rows_.empty()) {
            return 0;
        }
        wheel_remainder_ += GET_WHEEL_DELTA_WPARAM(wparam);
        const int lines = wheel_remainder_ / WHEEL_DELTA;
        wheel_remainder_ -= lines * WHEEL_DELTA;
        if (lines == 0) {
            return 0;
        }
        const int visible = std::max(
            1, static_cast<int>(ui::rect_height(ListBodyRect()) / ui::kRowHeight));
        const int max_scroll = std::max(0, static_cast<int>(rows_.size()) - visible);
        scroll_rows_ -= lines * 3;
        scroll_rows_ = std::clamp(scroll_rows_, 0, max_scroll);
        InvalidateRect(window_, nullptr, FALSE);
        return 0;
    }

    case WM_KEYDOWN:
        if (HandleKeyDown(wparam)) {
            return 0;
        }
        break;

    case WM_SYSKEYDOWN:
        if (wparam == VK_RETURN && screen_ == Screen::Search && SelectedItem() != nullptr) {
            ActivateSelected(false, true, true);
            return 0;
        }
        break;

    case WM_CHAR:
        HandleChar(static_cast<wchar_t>(wparam));
        return 0;

    case WM_TIMER:
        if (wparam == kSearchTimer) {
            KillTimer(window_, kSearchTimer);
            SubmitSearch();
        } else if (wparam == kStatusTimer) {
            RefreshStatus();
        } else if (wparam == kCaretTimer) {
            if (active_ && (focus_ == FocusTarget::Search ||
                            (focus_ == FocusTarget::Options && options_editing_))) {
                caret_visible_ = !caret_visible_;
                InvalidateRect(window_, nullptr, FALSE);
            } else if (!caret_visible_) {
                caret_visible_ = true;
            }
        } else if (wparam == kScreenshotTimer) {
            KillTimer(window_, kScreenshotTimer);
            FinishScreenshot();
        } else if (wparam == kHideTimer) {
            KillTimer(window_, kHideTimer);
            if (settings_.hide_on_focus_loss && !screenshot_pending_ &&
                GetForegroundWindow() != window_) {
                HideToTray();
            }
        }
        return 0;

    case WM_HOTKEY:
        if (wparam == kHotkeyId) {
            ToggleLauncher();
            return 0;
        }
        break;

    case kResultsMessage: {
        std::unique_ptr<SearchResults> payload(reinterpret_cast<SearchResults*>(lparam));
        if (payload) {
            OnResults(std::move(*payload));
        }
        return 0;
    }

    case kShowMessage:
        ShowLauncher();
        return 0;

    case kUiMenuCommandMessage: {
        const MenuCommand command = static_cast<MenuCommand>(static_cast<int>(wparam));
        CloseMenu();
        RunMenuCommand(command);
        return 0;
    }

    case kTrayMessage:
        switch (LOWORD(lparam)) {
        case WM_LBUTTONUP:
            ShowLauncher();
            break;
        case WM_LBUTTONDBLCLK:
            ShowLauncher();
            break;
        case WM_RBUTTONUP:
            ShowTrayMenu();
            break;
        default:
            break;
        }
        return 0;

    case WM_GETOBJECT:
        if (static_cast<LONG>(lparam) == UiaRootObjectId) {
            const LRESULT result = uia_.HandleGetObject(wparam, lparam);
            if (result != 0) {
                return result;
            }
        }
        break;

    case WM_CLOSE:
        if (quitting_ || screenshot_pending_) {
            DestroyWindow(window_);
            window_ = nullptr;
        } else {
            HideToTray();
        }
        return 0;

    case WM_DESTROY:
        quitting_ = true;
        KillTimer(window_, kSearchTimer);
        KillTimer(window_, kStatusTimer);
        KillTimer(window_, kCaretTimer);
        KillTimer(window_, kScreenshotTimer);
        KillTimer(window_, kHideTimer);
        RemoveTrayIcon();
        RemoveHotkey();
        if (search_engine_) {
            search_engine_->Stop();
        }
        indexer_.Stop(true);
        uia_.Detach();
        renderer_.Shutdown();
        SaveSettings();
        PostQuitMessage(0);
        return 0;

    case WM_QUERYENDSESSION:
        return TRUE;

    case WM_ENDSESSION:
        if (wparam != FALSE) {
            quitting_ = true;
        }
        return 0;

    default:
        break;
    }
    return DefWindowProcW(window_, message, wparam, lparam);
}

} // namespace uf::app

namespace uf::app {

void MainWindow::Layout() {
    if (!initialized_) {
        return;
    }
    title_bar_.Layout(D2D1::RectF(0.0f, 0.0f, renderer_.width(), ui::kTitleBarHeight));
    const int visible =
        std::max(1, static_cast<int>(ui::rect_height(ListBodyRect()) / ui::kRowHeight));
    const int max_scroll = std::max(0, static_cast<int>(rows_.size()) - visible);
    scroll_rows_ = std::clamp(scroll_rows_, 0, max_scroll);
    EnsureSelectionVisible();
    options_scroll_ = std::clamp(options_scroll_, 0, OptionsMaxScroll());
    if (screen_ == Screen::Options) {
        EnsureOptionsVisible();
    }
}

float MainWindow::DipScale() const {
    if (dpi_override_ > 0.0f) {
        return dpi_override_ / 96.0f;
    }
    UINT dpi = window_ != nullptr ? GetDpiForWindow(window_) : 96;
    if (dpi == 0) {
        dpi = 96;
    }
    return static_cast<float>(dpi) / 96.0f;
}

D2D1_RECT_F MainWindow::SearchRect() const {
    const float width = std::max(1.0f, renderer_.width());
    const float top = ui::kTitleBarHeight + ui::kSearchTopPadding;
    return D2D1::RectF(ui::kSearchSidePadding, top, width - ui::kSearchSidePadding,
                       top + ui::kSearchHeight);
}

D2D1_RECT_F MainWindow::ChipsRect() const {
    const float top = SearchRect().bottom + ui::kChipTopPadding;
    return D2D1::RectF(ui::kSearchSidePadding, top, std::max(1.0f, renderer_.width()) -
                                                       ui::kSearchSidePadding,
                       top + ui::kChipHeight);
}

D2D1_RECT_F MainWindow::ChipRect(std::size_t index) const {
    static const wchar_t* const labels[] = { L"All", L"Files", L"Folders", L"Apps" };
    float left = ChipsRect().left;
    const float top = ChipsRect().top;
    for (std::size_t chip = 0; chip < 4; ++chip) {
        const std::wstring label = core::tr(labels[chip]);
        const float width = ui::kChipSidePadding * 2.0f + ui::kChipIconSize +
                            ui::kChipTextGap + 4.0f +
                            renderer_.measure_text(label, kChipTextSize,
                                                   DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (chip == index) {
            return D2D1::RectF(left, top, left + width, top + ui::kChipHeight);
        }
        left += width + ui::kChipGap;
    }
    return {};
}

D2D1_RECT_F MainWindow::ContentRect() const {
    const float top = ChipsRect().bottom + 12.0f;
    return D2D1::RectF(0.0f, top, std::max(1.0f, renderer_.width()),
                       std::max(top, renderer_.height() - ui::kStatusBarHeight));
}

D2D1_RECT_F MainWindow::ListRect() const {
    const D2D1_RECT_F content = ContentRect();
    const float right = DetailVisible() ? content.right - ui::kDetailWidth : content.right;
    return D2D1::RectF(content.left, content.top, std::max(content.left, right), content.bottom);
}

D2D1_RECT_F MainWindow::ListBodyRect() const {
    const D2D1_RECT_F list = ListRect();
    return D2D1::RectF(list.left + ui::kListSideMargin,
                       list.top + ui::kListHeaderHeight,
                       std::max(list.left + ui::kListSideMargin,
                                list.right - ui::kListSideMargin),
                       std::max(list.top + ui::kListHeaderHeight, list.bottom - 4.0f));
}

D2D1_RECT_F MainWindow::DetailRect() const {
    const D2D1_RECT_F content = ContentRect();
    return D2D1::RectF(content.right - ui::kDetailWidth, content.top, content.right,
                       content.bottom);
}

bool MainWindow::DetailVisible() const {
    return detail_.valid && renderer_.width() >= 840.0f;
}

D2D1_RECT_F MainWindow::StatusRect() const {
    const float height = renderer_.height();
    return D2D1::RectF(0.0f, height - ui::kStatusBarHeight,
                       std::max(1.0f, renderer_.width()), height);
}

D2D1_RECT_F MainWindow::ClearButtonRect() const {
    const D2D1_RECT_F search = SearchRect();
    return D2D1::RectF(search.right - 38.0f, search.top + 8.0f, search.right - 10.0f,
                       search.bottom - 8.0f);
}

D2D1_RECT_F MainWindow::GearRect() const {
    const float right = std::max(1.0f, renderer_.width()) - ui::kTitleBarControlsWidth - 8.0f;
    return D2D1::RectF(right - 30.0f, 8.0f, right, 38.0f);
}

D2D1_RECT_F MainWindow::OptionsRect() const {
    const float width = std::max(1.0f, renderer_.width());
    const float height = std::max(1.0f, renderer_.height());
    const float content_width =
        std::min(ui::kOptionsMaxWidth,
                 std::max(240.0f, width - ui::kOptionsSidePadding * 2.0f));
    const float left = (width - content_width) * 0.5f;
    const float top = ui::kTitleBarHeight;
    return D2D1::RectF(left, top, left + content_width,
                       std::max(top, height - ui::kStatusBarHeight));
}

D2D1_RECT_F MainWindow::OptionsListRect() const {
    const D2D1_RECT_F options = OptionsRect();
    const float top = options.top + ui::kOptionsHeaderHeight;
    return D2D1::RectF(options.left, top, options.right,
                       std::max(top, options.bottom - 6.0f));
}

D2D1_RECT_F MainWindow::OptionsBackRect() const {
    const D2D1_RECT_F options = OptionsRect();
    const float top = options.top + (ui::kOptionsHeaderHeight - ui::kOptionsBackSize) * 0.5f;
    return D2D1::RectF(options.left + 6.0f, top, options.left + 6.0f + ui::kOptionsBackSize,
                       top + ui::kOptionsBackSize);
}

float MainWindow::OptionRowHeight(const OptionRow& row) const {
    switch (row.kind) {
    case OptionRow::Kind::Heading:
        return ui::kOptionsHeadingHeight;
    case OptionRow::Kind::Edit:
        return 40.0f;
    case OptionRow::Kind::Text:
        return row.action != OptionAction::None ? ui::kOptionsRowHeight : 32.0f;
    case OptionRow::Kind::Action:
    case OptionRow::Kind::Toggle:
    default:
        return ui::kOptionsRowHeight;
    }
}

D2D1_RECT_F MainWindow::OptionsRowRect(std::size_t index) const {
    if (index >= option_rows_.size()) {
        return {};
    }
    const D2D1_RECT_F list = OptionsListRect();
    float y = list.top - static_cast<float>(options_scroll_);
    for (std::size_t cursor = 0; cursor < index; ++cursor) {
        y += OptionRowHeight(option_rows_[cursor]);
    }
    const float height = OptionRowHeight(option_rows_[index]);
    return D2D1::RectF(list.left + 8.0f, y, list.right - 16.0f, y + height);
}

D2D1_RECT_F MainWindow::OptionsEditAddRect() const {
    for (std::size_t index = 0; index < option_rows_.size(); ++index) {
        if (option_rows_[index].kind != OptionRow::Kind::Edit) {
            continue;
        }
        const D2D1_RECT_F row = OptionsRowRect(index);
        const float field_top = row.top + 4.0f;
        const float field_bottom = row.bottom - 4.0f;
        return D2D1::RectF(row.right - 2.0f - 8.0f - ui::kOptionsAddButtonWidth,
                           field_top + 2.0f, row.right - 2.0f - 4.0f, field_bottom - 2.0f);
    }
    return {};
}

int MainWindow::OptionsHitTest(float x, float y) const {
    const D2D1_RECT_F list = OptionsListRect();
    if (!ui::contains(list, x, y)) {
        return -1;
    }
    float top = list.top - static_cast<float>(options_scroll_);
    for (std::size_t index = 0; index < option_rows_.size(); ++index) {
        const float height = OptionRowHeight(option_rows_[index]);
        if (y >= top && y < top + height) {
            return static_cast<int>(index);
        }
        top += height;
    }
    return -1;
}

int MainWindow::OptionsMaxScroll() const {
    float total = 0.0f;
    for (const OptionRow& row : option_rows_) {
        total += OptionRowHeight(row);
    }
    const float visible = ui::rect_height(OptionsListRect());
    return std::max(0, static_cast<int>(std::ceil(total - visible)));
}

D2D1_RECT_F MainWindow::MenuRect() const {
    float height = ui::kMenuPadding * 2.0f;
    for (const MenuEntry& entry : menu_entries_) {
        if (entry.heading) {
            height += menu_heading_height_;
        } else if (entry.separator) {
            height += ui::kMenuSeparator;
        } else {
            height += menu_row_height_;
        }
    }
    const float width = menu_width_;
    const float margin = ui::kMenuEdgeMargin;
    if (menu_context_) {
        const float max_left = std::max(margin, renderer_.width() - width - margin);
        float left = std::clamp(menu_anchor_.x, margin, max_left);
        float top = menu_anchor_.y;
        if (top + height > renderer_.height() - margin) {
            top = std::max(margin, menu_anchor_.y - height);
        }
        return D2D1::RectF(left, top, left + width, top + height);
    }
    const float right = std::max(1.0f, renderer_.width()) - margin;
    float top = GearRect().bottom + ui::kMenuPadding;
    const float bottom_margin = ui::kStatusBarHeight + margin;
    if (top + height > renderer_.height() - bottom_margin) {
        top = std::max(margin, renderer_.height() - bottom_margin - height);
    }
    return D2D1::RectF(right - width, top, right, top + height);
}

D2D1_RECT_F MainWindow::MenuRowRect(std::size_t index) const {
    const D2D1_RECT_F rect = MenuRect();
    float top = rect.top + ui::kMenuPadding;
    for (std::size_t entry_index = 0; entry_index < menu_entries_.size(); ++entry_index) {
        const MenuEntry& entry = menu_entries_[entry_index];
        float height = menu_row_height_;
        if (entry.heading) {
            height = menu_heading_height_;
        } else if (entry.separator) {
            height = ui::kMenuSeparator;
        }
        if (entry_index == index) {
            return D2D1::RectF(rect.left + ui::kMenuPadding, top, rect.right - ui::kMenuPadding,
                               top + height);
        }
        top += height;
    }
    return {};
}

D2D1_RECT_F MainWindow::DetailActionRect(int index) const {
    if (!DetailVisible()) {
        return {};
    }
    const D2D1_RECT_F detail = DetailRect();
    const float left = detail.left + ui::kDetailPadding;
    const float right = detail.right - ui::kDetailPadding;
    const float bottom = detail.bottom - 20.0f;
    switch (index) {
    case 0:
        return D2D1::RectF(left, bottom - 30.0f, right, bottom);
    case 1:
        return D2D1::RectF(left, bottom - 68.0f, right, bottom - 38.0f);
    case 2:
        return D2D1::RectF(left, bottom - 106.0f, right, bottom - 76.0f);
    default:
        return {};
    }
}

D2D1_RECT_F MainWindow::RowRect(std::size_t row) const {
    const D2D1_RECT_F body = ListBodyRect();
    const float top = body.top + (static_cast<float>(row) - static_cast<float>(scroll_rows_)) *
                                     ui::kRowHeight;
    return D2D1::RectF(body.left + ui::kRowInset, top + ui::kRowInset,
                       body.right - ui::kRowInset, top + ui::kRowHeight - ui::kRowInset);
}

RECT MainWindow::UiaScreenRect(D2D1_RECT_F rect) const {
    POINT origin{ 0, 0 };
    if (window_ != nullptr) {
        ClientToScreen(window_, &origin);
    }
    const float scale = DipScale();
    RECT result{};
    result.left = origin.x + static_cast<LONG>(std::lround(rect.left * scale));
    result.top = origin.y + static_cast<LONG>(std::lround(rect.top * scale));
    result.right = origin.x + static_cast<LONG>(std::lround(rect.right * scale));
    result.bottom = origin.y + static_cast<LONG>(std::lround(rect.bottom * scale));
    return result;
}

void MainWindow::DrawTrimmed(std::wstring_view text, D2D1_RECT_F rect, float size,
                             DWRITE_FONT_WEIGHT weight, D2D1_COLOR_F color,
                             DWRITE_TEXT_ALIGNMENT alignment, float vertical_padding) {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr || text.empty()) {
        return;
    }
    ID2D1SolidColorBrush* brush = renderer_.brush(color);
    if (brush == nullptr) {
        return;
    }
    ComPtr<IDWriteTextLayout> layout = renderer_.create_layout(text, size, weight);
    if (!layout) {
        return;
    }
    const float width = std::max(1.0f, ui::rect_width(rect));
    layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    layout->SetMaxWidth(width);
    layout->SetTextAlignment(alignment);
    layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    DWRITE_TRIMMING trimming{};
    trimming.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
    ComPtr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(renderer_.dwrite_factory()->CreateEllipsisTrimmingSign(layout.Get(),
                                                                         &ellipsis)) &&
        ellipsis) {
        layout->SetTrimming(&trimming, ellipsis.Get());
    }
    const float line_height = size * 1.45f;
    const float y = rect.top + std::max(0.0f, (ui::rect_height(rect) - line_height) * 0.5f) +
                    vertical_padding;
    target->DrawTextLayout(D2D1::Point2F(rect.left, y), layout.Get(), brush,
                           D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void MainWindow::DrawPathTrimmed(std::wstring_view path, D2D1_RECT_F rect, float size,
                                 DWRITE_FONT_WEIGHT weight, D2D1_COLOR_F color,
                                 DWRITE_TEXT_ALIGNMENT alignment) {
    if (path.empty()) {
        return;
    }
    const float width = std::max(1.0f, ui::rect_width(rect));
    if (renderer_.measure_text(path, size, weight) <= width) {
        DrawTrimmed(path, rect, size, weight, color, alignment);
        return;
    }
    std::wstring shortened = core::shorten_path(path, path.size() - 1);
    while (shortened.size() > 8 && renderer_.measure_text(shortened, size, weight) > width) {
        shortened = core::shorten_path(path, shortened.size() - 1);
    }
    DrawTrimmed(shortened, rect, size, weight, color, alignment);
}

void MainWindow::Paint() {
    if (!renderer_.Begin(theme_.window)) {
        return;
    }
    title_bar_.Paint(renderer_, theme_, maximized_ || IsZoomed(window_) != FALSE, active_);
    PaintTitleExtras();
    if (screen_ == Screen::Options) {
        PaintOptions();
    } else {
        PaintSearch();
        PaintChips();
        PaintList();
        PaintDetail();
    }
    PaintStatus();
    if (menu_open_) {
        PaintMenu();
    }
    renderer_.End();
}

void MainWindow::PaintTitleExtras() {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const D2D1_RECT_F gear = GearRect();
    const bool options_page = screen_ == Screen::Options;
    if (hover_gear_ || options_page) {
        if (ID2D1SolidColorBrush* fill = renderer_.brush(options_page ? theme_.active : theme_.hover)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(gear, 6.0f, 6.0f), fill);
        }
    }
    const D2D1_RECT_F icon_rect =
        D2D1::RectF(gear.left + 7.0f, gear.top + 7.0f, gear.right - 7.0f, gear.bottom - 7.0f);
    ui::draw_icon(renderer_, ui::Icon::Gear, icon_rect,
                  (hover_gear_ || options_page) ? theme_.text : theme_.text_muted, 1.15f);

    const D2D1_RECT_F hint =
        D2D1::RectF(gear.left - 96.0f, ui::kTitleBarHeight * 0.5f - 9.0f, gear.left - 10.0f,
                    ui::kTitleBarHeight * 0.5f + 9.0f);
    renderer_.draw_text(L"Ctrl+Alt+Space", hint, 9.0f, DWRITE_FONT_WEIGHT_MEDIUM,
                        theme_.text_muted, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void MainWindow::PaintSearch() {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const D2D1_RECT_F rect = SearchRect();
    const bool focused = focus_ == FocusTarget::Search;
    if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.raised)) {
        target->FillRoundedRectangle(
            D2D1::RoundedRect(rect, ui::kSearchRadius, ui::kSearchRadius), fill);
    }
    if (ID2D1SolidColorBrush* border = renderer_.brush(focused ? theme_.accent : theme_.border)) {
        target->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(rect.left + 0.5f, rect.top + 0.5f, rect.right - 0.5f,
                                          rect.bottom - 0.5f),
                              ui::kSearchRadius, ui::kSearchRadius),
            border, focused ? 1.5f : 1.0f);
    }
    const D2D1_RECT_F icon_rect =
        D2D1::RectF(rect.left + 16.0f, rect.top + (ui::kSearchHeight - ui::kSearchIconSize) * 0.5f,
                    rect.left + 16.0f + ui::kSearchIconSize,
                    rect.top + (ui::kSearchHeight + ui::kSearchIconSize) * 0.5f);
    ui::draw_icon(renderer_, ui::Icon::Search, icon_rect,
                  focused ? theme_.text_secondary : theme_.text_muted, 1.4f);

    const D2D1_RECT_F text_rect =
        D2D1::RectF(rect.left + ui::kSearchTextLeft, rect.top + 8.0f,
                    rect.right - (text_.empty() ? ui::kSearchTextRightPadding : 46.0f),
                    rect.bottom - 8.0f);
    if (text_.empty()) {
        renderer_.draw_text(core::tr(L"Search files, folders and apps"), text_rect, 12.5f,
                            DWRITE_FONT_WEIGHT_MEDIUM, theme_.text_muted);
    } else {
        const float available = std::max(1.0f, ui::rect_width(text_rect));
        const auto measure_prefix = [&](std::size_t end) {
            return renderer_.measure_text(std::wstring_view(text_).substr(0, end), 12.5f,
                                          DWRITE_FONT_WEIGHT_MEDIUM);
        };
        std::size_t start = 0;
        while (start < caret_ && measure_prefix(caret_) - measure_prefix(start) > available - 6.0f) {
            ++start;
        }
        renderer_.push_clip(text_rect);
        if (HasSelection()) {
            const std::size_t selection_begin = std::min(selection_start_, selection_end_);
            const std::size_t selection_end = std::max(selection_start_, selection_end_);
            if (selection_end > start) {
                const std::size_t visible_begin = std::max(selection_begin, start);
                const float x0 = text_rect.left + measure_prefix(visible_begin) - measure_prefix(start);
                const float x1 = text_rect.left + measure_prefix(selection_end) - measure_prefix(start);
                if (ID2D1SolidColorBrush* selection = renderer_.brush(theme_.accent_soft)) {
                    target->FillRectangle(
                        D2D1::RectF(x0, text_rect.top + 2.0f, std::max(x0 + 1.0f, x1),
                                    text_rect.bottom - 2.0f),
                        selection);
                }
            }
        }
        renderer_.draw_text(std::wstring_view(text_).substr(start), text_rect, 12.5f,
                            DWRITE_FONT_WEIGHT_MEDIUM, theme_.text);
        if (focused && caret_visible_) {
            const float caret_x = text_rect.left + measure_prefix(caret_) - measure_prefix(start);
            if (ID2D1SolidColorBrush* caret = renderer_.brush(theme_.text)) {
                target->FillRectangle(
                    D2D1::RectF(caret_x, text_rect.top + 1.0f, caret_x + 1.2f,
                                text_rect.bottom - 1.0f),
                    caret);
            }
        }
        renderer_.pop_clip();

        const D2D1_RECT_F clear = ClearButtonRect();
        if (hover_clear_ || pressed_clear_) {
            if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.hover)) {
                target->FillRoundedRectangle(D2D1::RoundedRect(clear, 5.0f, 5.0f), fill);
            }
        }
        ui::draw_icon(renderer_, ui::Icon::Close,
                      D2D1::RectF(clear.left + 7.0f, clear.top + 7.0f, clear.right - 7.0f,
                                  clear.bottom - 7.0f),
                      hover_clear_ ? theme_.text : theme_.text_muted, 1.2f);
    }
}

void MainWindow::PaintChips() {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    static const wchar_t* const labels[] = { L"All", L"Files", L"Folders", L"Apps" };
    static const ui::Icon icons[] = { ui::Icon::Search, ui::Icon::File, ui::Icon::Folder,
                                      ui::Icon::Grid };
    for (std::size_t index = 0; index < 4; ++index) {
        const D2D1_RECT_F rect = ChipRect(index);
        const bool selected = static_cast<std::size_t>(filter_) == index;
        const bool hovered = hover_chip_ == static_cast<int>(index);
        if (selected) {
            if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.accent_soft)) {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(rect, ui::kChipRadius, ui::kChipRadius), fill);
            }
            if (ID2D1SolidColorBrush* border = renderer_.brush(theme_.accent)) {
                target->DrawRoundedRectangle(
                    D2D1::RoundedRect(D2D1::RectF(rect.left + 0.5f, rect.top + 0.5f,
                                                  rect.right - 0.5f, rect.bottom - 0.5f),
                                      ui::kChipRadius, ui::kChipRadius),
                    border, 1.0f);
            }
        } else if (hovered) {
            if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.hover)) {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(rect, ui::kChipRadius, ui::kChipRadius), fill);
            }
        }
        const D2D1_COLOR_F color = selected ? theme_.accent
                                             : (hovered ? theme_.text : theme_.text_secondary);
        const D2D1_RECT_F icon_rect =
            D2D1::RectF(rect.left + ui::kChipSidePadding,
                        rect.top + (ui::kChipHeight - ui::kChipIconSize) * 0.5f,
                        rect.left + ui::kChipSidePadding + ui::kChipIconSize,
                        rect.top + (ui::kChipHeight + ui::kChipIconSize) * 0.5f);
        ui::draw_icon(renderer_, icons[index], icon_rect, color, 1.2f);
        const D2D1_RECT_F text_rect =
            D2D1::RectF(icon_rect.right + ui::kChipTextGap, rect.top, rect.right - ui::kChipSidePadding,
                        rect.bottom);
        renderer_.draw_text(core::tr(labels[index]), text_rect, kChipTextSize,
                            DWRITE_FONT_WEIGHT_SEMI_BOLD, color);
    }
}

void MainWindow::PaintList() {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const D2D1_RECT_F list = ListRect();
    const D2D1_RECT_F body = ListBodyRect();
    if (!text_.empty() && !rows_.empty()) {
        renderer_.draw_tracked_text(core::tr(L"Results"),
                                    D2D1::RectF(body.left + 10.0f, list.top, body.left + 160.0f,
                                                list.top + ui::kListHeaderHeight),
                                    9.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text_muted, 1.2f);
        const std::wstring summary = matches_text(results_.total_matches);
        renderer_.draw_text(summary,
                            D2D1::RectF(body.left, list.top, body.right - 10.0f,
                                        list.top + ui::kListHeaderHeight),
                            9.5f, DWRITE_FONT_WEIGHT_MEDIUM, theme_.text_muted,
                            DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    renderer_.push_clip(body);
    if (rows_.empty()) {
        renderer_.pop_clip();
        PaintEmptyState(list);
        return;
    }

    const int visible =
        std::max(1, static_cast<int>(ui::rect_height(body) / ui::kRowHeight));
    const int first = scroll_rows_;
    const int last = std::min(static_cast<int>(rows_.size()), first + visible + 1);
    for (int row_index = first; row_index < last; ++row_index) {
        const Row& row = rows_[static_cast<std::size_t>(row_index)];
        const D2D1_RECT_F rect = RowRect(static_cast<std::size_t>(row_index));
        if (row.header) {
            renderer_.draw_tracked_text(row.title,
                                        D2D1::RectF(rect.left + 10.0f, rect.top, rect.right,
                                                    rect.bottom),
                                        8.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text_muted,
                                        1.3f);
            continue;
        }
        if (row.item >= items_.size()) {
            continue;
        }
        const SearchResultItem& item = items_[row.item];
        const bool selected = row_index == selected_row_;
        const bool hovered = row_index == hover_row_;
        if (selected) {
            if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.selection)) {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(rect, ui::kRowRadius, ui::kRowRadius), fill);
            }
            if (ID2D1SolidColorBrush* accent = renderer_.brush(theme_.accent)) {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(D2D1::RectF(rect.left + 6.0f, rect.top + 9.0f,
                                                  rect.left + 8.2f, rect.bottom - 9.0f),
                                      1.1f, 1.1f),
                    accent);
            }
        } else if (hovered) {
            if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.hover)) {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(rect, ui::kRowRadius, ui::kRowRadius), fill);
            }
        }
        const D2D1_COLOR_F primary = selected ? theme_.selection_text : theme_.text;
        const D2D1_COLOR_F secondary =
            selected ? theme_.selection_text_secondary : theme_.text_muted;
        const ui::Icon icon = item.app_entry ? ui::Icon::Grid
                                             : (item.folder ? ui::Icon::Folder : ui::Icon::File);
        const D2D1_RECT_F icon_rect =
            D2D1::RectF(rect.left + 12.0f, rect.top + (ui::kRowHeight - ui::kRowIconSize) * 0.5f,
                        rect.left + 12.0f + ui::kRowIconSize,
                        rect.top + (ui::kRowHeight + ui::kRowIconSize) * 0.5f);
        ui::draw_icon(renderer_, icon, icon_rect, selected ? theme_.selection_text : theme_.accent,
                      1.25f);

        const float row_width = ui::rect_width(rect);
        const float location_width = std::min(240.0f, std::max(90.0f, row_width * 0.38f));
        const D2D1_RECT_F name_rect =
            D2D1::RectF(icon_rect.right + ui::kRowGap, rect.top,
                        rect.right - location_width - 22.0f, rect.bottom);
        DrawTrimmed(item.name, name_rect, kRowNameSize,
                    selected ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_MEDIUM, primary);
        std::wstring location = item.app_entry ? core::tr(L"App") : item.location;
        const D2D1_RECT_F location_rect =
            D2D1::RectF(name_rect.right + 10.0f, rect.top, rect.right - 12.0f, rect.bottom);
        DrawPathTrimmed(location, location_rect, kRowLocationSize, DWRITE_FONT_WEIGHT_MEDIUM,
                        secondary, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    renderer_.pop_clip();

    const int total = static_cast<int>(rows_.size());
    if (total > visible) {
        const D2D1_RECT_F track =
            D2D1::RectF(body.right - 3.0f, body.top + 2.0f, body.right - 1.0f, body.bottom - 2.0f);
        if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.hover)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(track, 1.0f, 1.0f), fill);
        }
        const float track_height = ui::rect_height(track);
        const float thumb_height =
            std::max(ui::kScrollThumbMin, track_height * static_cast<float>(visible) / total);
        const float max_scroll = static_cast<float>(std::max(1, total - visible));
        const float offset =
            (track_height - thumb_height) * (static_cast<float>(scroll_rows_) / max_scroll);
        const D2D1_RECT_F thumb =
            D2D1::RectF(track.left, track.top + offset, track.right, track.top + offset + thumb_height);
        if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.scrollbar)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(thumb, 1.0f, 1.0f), fill);
        }
    }
}

void MainWindow::PaintEmptyState(D2D1_RECT_F area) {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const bool searching = !text_.empty();
    const bool indexing = index_status_.phase != core::search::IndexProgress::Phase::Ready &&
                          index_status_.phase != core::search::IndexProgress::Phase::Error;
    std::wstring title;
    std::wstring subtitle;
    std::wstring hint;
    if (searching && !indexing) {
        title = core::tr(L"No results");
        subtitle = core::tr(L"Nothing matches this search.");
        hint = core::tr(L"Try a shorter word, an extension like .png, or a path like path:Documents.");
    } else if (indexing || index_status_.phase == core::search::IndexProgress::Phase::Error) {
        title = phase_text(index_status_.phase);
        if (!index_status_.detail.empty()) {
            subtitle = core::shorten_path(index_status_.detail, 72);
        } else if (index_status_.phase ==
                   core::search::IndexProgress::Phase::WaitingForElevation) {
            subtitle = core::tr(L"The MFT index needs administrator rights. The folder index works without them.");
        } else {
            subtitle = core::tr(L"The first index takes a few seconds.");
        }
        const std::uint64_t total = index_status_.files + index_status_.folders;
        if (total > 0) {
            hint = item_count_text(total);
        } else if (index_status_.phase ==
                   core::search::IndexProgress::Phase::WaitingForElevation) {
            hint = core::tr(L"Restart elevated");
        } else {
            hint = core::tr(L"Indexing in the background");
        }
    } else {
        title = core::tr(L"Type to search your files");
        subtitle = core::tr(L"Unforgettable Search indexes the names of your files, folders and Start Menu apps locally. Nothing leaves this PC.");
        hint = core::tr(L"Search syntax: ext:png, path:Documents, folder:, file:, !draft, \"exact phrase\".");
    }

    const float width = std::min(440.0f, std::max(200.0f, ui::rect_width(area) - 80.0f));
    const float left = area.left + (ui::rect_width(area) - width) * 0.5f;
    const float center = area.top + ui::rect_height(area) * 0.5f;
    const float icon_size = 26.0f;
    const D2D1_RECT_F icon_rect =
        D2D1::RectF(left + (width - icon_size) * 0.5f, center - 92.0f,
                    left + (width + icon_size) * 0.5f, center - 92.0f + icon_size);
    ui::draw_icon(renderer_, searching ? ui::Icon::Search : ui::Icon::Info, icon_rect,
                  theme_.text_muted, 1.3f);
    renderer_.draw_text(title, D2D1::RectF(left, center - 52.0f, left + width, center - 24.0f),
                        15.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text,
                        DWRITE_TEXT_ALIGNMENT_CENTER);
    renderer_.draw_text(subtitle,
                        D2D1::RectF(left, center - 18.0f, left + width, center + 32.0f), 10.5f,
                        DWRITE_FONT_WEIGHT_REGULAR, theme_.text_secondary,
                        DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);
    renderer_.draw_text(hint, D2D1::RectF(left, center + 46.0f, left + width, center + 72.0f),
                        10.0f, DWRITE_FONT_WEIGHT_REGULAR, theme_.text_muted,
                        DWRITE_TEXT_ALIGNMENT_CENTER);
}

void MainWindow::PaintDetail() {
    if (!DetailVisible()) {
        return;
    }
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const D2D1_RECT_F detail = DetailRect();
    if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.content)) {
        target->FillRectangle(detail, fill);
    }
    if (ID2D1SolidColorBrush* border = renderer_.brush(theme_.border)) {
        target->DrawLine(D2D1::Point2F(detail.left + 0.5f, detail.top),
                         D2D1::Point2F(detail.left + 0.5f, detail.bottom), border, 1.0f);
    }
    renderer_.push_clip(detail);
    const float left = detail.left + ui::kDetailPadding;
    const float right = detail.right - ui::kDetailPadding;
    renderer_.draw_tracked_text(core::tr(L"Details"),
                                D2D1::RectF(left, detail.top + 16.0f, right, detail.top + 38.0f),
                                8.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text_muted, 1.3f);

    const D2D1_RECT_F tile = D2D1::RectF(left, detail.top + 44.0f, left + 38.0f,
                                         detail.top + 82.0f);
    if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.accent_soft)) {
        target->FillRoundedRectangle(D2D1::RoundedRect(tile, 9.0f, 9.0f), fill);
    }
    const ui::Icon icon = detail_.app ? ui::Icon::Grid
                                       : (detail_.folder ? ui::Icon::Folder : ui::Icon::File);
    ui::draw_icon(renderer_, icon,
                  D2D1::RectF(tile.left + 10.0f, tile.top + 10.0f, tile.right - 10.0f,
                              tile.bottom - 10.0f),
                  theme_.accent, 1.3f);
    DrawTrimmed(detail_.name,
                D2D1::RectF(tile.right + 10.0f, tile.top + 2.0f, right, tile.top + 24.0f),
                13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text);
    DrawTrimmed(detail_.kind,
                D2D1::RectF(tile.right + 10.0f, tile.top + 22.0f, right, tile.top + 38.0f),
                9.5f, DWRITE_FONT_WEIGHT_MEDIUM, theme_.text_muted);

    float y = detail.top + 100.0f;
    const float field_limit = DetailActionRect(2).top - 8.0f;
    const auto field = [&](const wchar_t* label, const std::wstring& value, bool is_path = false) {
        if (value.empty() || y + 32.0f > field_limit) {
            return;
        }
        renderer_.draw_text(core::tr(label), D2D1::RectF(left, y, right, y + 14.0f), 8.5f,
                            DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text_muted);
        if (is_path) {
            DrawPathTrimmed(value, D2D1::RectF(left, y + 14.0f, right, y + 32.0f),
                            kDetailValueSize, DWRITE_FONT_WEIGHT_REGULAR, theme_.text);
        } else {
            DrawTrimmed(value, D2D1::RectF(left, y + 14.0f, right, y + 32.0f), kDetailValueSize,
                        DWRITE_FONT_WEIGHT_REGULAR, theme_.text);
        }
        if (ID2D1SolidColorBrush* line = renderer_.brush(theme_.border)) {
            target->DrawLine(D2D1::Point2F(left, y + 39.5f), D2D1::Point2F(right, y + 39.5f),
                             line, 1.0f);
        }
        y += 46.0f;
    };
    field(L"Kind", detail_.kind);
    if (detail_.app) {
        field(L"Shortcut", detail_.path, true);
        field(L"Target", detail_.target, true);
        field(L"Modified", detail_.modified);
    } else {
        field(L"Size", detail_.size);
        field(L"Modified", detail_.modified);
        field(L"Location", detail_.location, true);
    }

    const auto paint_button = [&](int index, const std::wstring& label, bool primary) {
        const D2D1_RECT_F rect = DetailActionRect(index);
        const bool hovered = hover_action_ == index;
        if (primary) {
            if (ID2D1SolidColorBrush* fill =
                    renderer_.brush(hovered ? theme_.accent_hover : theme_.accent)) {
                target->FillRoundedRectangle(
                    D2D1::RoundedRect(rect, ui::kButtonRadius, ui::kButtonRadius), fill);
            }
        } else {
            if (hovered) {
                if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.hover)) {
                    target->FillRoundedRectangle(
                        D2D1::RoundedRect(rect, ui::kButtonRadius, ui::kButtonRadius), fill);
                }
            }
            if (ID2D1SolidColorBrush* border =
                    renderer_.brush(hovered ? theme_.border_strong : theme_.border)) {
                target->DrawRoundedRectangle(
                    D2D1::RoundedRect(D2D1::RectF(rect.left + 0.5f, rect.top + 0.5f,
                                                  rect.right - 0.5f, rect.bottom - 0.5f),
                                      ui::kButtonRadius, ui::kButtonRadius),
                    border, 1.0f);
            }
        }
        renderer_.draw_text(label, rect, 10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            primary ? theme_.on_accent : theme_.text,
                            DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    paint_button(0, detail_.app ? core::tr(L"Run app") : core::tr(L"Open"), true);
    paint_button(1, core::tr(L"Reveal in Explorer"), false);
    paint_button(2, core::tr(L"Properties"), false);
    renderer_.pop_clip();
}

void MainWindow::PaintStatus() {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const D2D1_RECT_F rect = StatusRect();
    if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.chrome)) {
        target->FillRectangle(rect, fill);
    }
    if (ID2D1SolidColorBrush* border = renderer_.brush(theme_.border)) {
        target->DrawLine(D2D1::Point2F(rect.left, rect.top + 0.5f),
                         D2D1::Point2F(rect.right, rect.top + 0.5f), border, 1.0f);
    }
    const bool transient = StatusMessageActive();
    const std::wstring text = transient ? status_message_ : StatusText();
    const bool ready = index_status_.phase == core::search::IndexProgress::Phase::Ready;
    const bool failed = index_status_.phase == core::search::IndexProgress::Phase::Error;
    const D2D1_COLOR_F dot = failed ? theme_.danger : (ready ? theme_.accent : theme_.warning);
    if (ID2D1SolidColorBrush* fill = renderer_.brush(dot)) {
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rect.left + 20.0f, rect.top + 14.0f),
                                          3.0f, 3.0f),
                            fill);
    }
    const std::wstring hint =
        hotkey_registered_ ? L"Ctrl+Alt+Space" : core::tr(L"Hotkey unavailable");
    const float hint_width =
        renderer_.measure_text(hint, kStatusSize, DWRITE_FONT_WEIGHT_MEDIUM);
    const float hint_left = rect.right - 20.0f - hint_width;
    const D2D1_RECT_F left_rect =
        D2D1::RectF(rect.left + 30.0f, rect.top, std::max(rect.left + 30.0f, hint_left - 220.0f),
                    rect.bottom);
    DrawTrimmed(text, left_rect, kStatusSize, DWRITE_FONT_WEIGHT_MEDIUM,
                transient ? theme_.text : theme_.text_secondary);

    if (!text_.empty() && results_.elapsed_ms > 0.0) {
        const std::wstring summary =
            matches_text(results_.total_matches) + L"  ·  " + milliseconds_text(results_.elapsed_ms);
        renderer_.draw_text(summary,
                            D2D1::RectF(std::max(left_rect.right, hint_left - 260.0f), rect.top,
                                        hint_left - 18.0f, rect.bottom),
                            kStatusSize, DWRITE_FONT_WEIGHT_MEDIUM, theme_.text_muted,
                            DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    renderer_.draw_text(hint,
                        D2D1::RectF(hint_left, rect.top, rect.right - 20.0f, rect.bottom),
                        kStatusSize, DWRITE_FONT_WEIGHT_MEDIUM,
                        hotkey_registered_ ? theme_.text_muted : theme_.warning,
                        DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void MainWindow::PaintMenu() {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const D2D1_RECT_F rect = MenuRect();
    ui::paint_floating_surface(renderer_, rect, 6, theme_, ui::kMenuRadius);
    renderer_.push_clip(rect);
    float y = rect.top + ui::kMenuPadding;
    for (std::size_t index = 0; index < menu_entries_.size(); ++index) {
        const MenuEntry& entry = menu_entries_[index];
        if (entry.heading) {
            renderer_.draw_tracked_text(entry.label,
                                        D2D1::RectF(rect.left + 16.0f, y, rect.right - 12.0f,
                                                    y + menu_heading_height_),
                                        8.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text_muted,
                                        1.2f);
            y += menu_heading_height_;
            continue;
        }
        if (entry.separator) {
            if (ID2D1SolidColorBrush* line = renderer_.brush(theme_.border)) {
                target->DrawLine(D2D1::Point2F(rect.left + 10.0f, y + 4.5f),
                                 D2D1::Point2F(rect.right - 10.0f, y + 4.5f), line, 1.0f);
            }
            y += ui::kMenuSeparator;
            continue;
        }
        const D2D1_RECT_F row =
            D2D1::RectF(rect.left + ui::kMenuPadding, y, rect.right - ui::kMenuPadding,
                        y + menu_row_height_);
        if (menu_hover_ == static_cast<int>(index) && entry.enabled) {
            if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.hover)) {
                target->FillRoundedRectangle(D2D1::RoundedRect(row, 6.0f, 6.0f), fill);
            }
        }
        const D2D1_COLOR_F color =
            entry.enabled ? theme_.text : theme_.text_muted;
        if (entry.checked) {
            const float icon_top = y + (menu_row_height_ - 12.0f) * 0.5f;
            ui::draw_icon(renderer_, ui::Icon::Check,
                          D2D1::RectF(rect.left + 16.0f, icon_top, rect.left + 28.0f,
                                      icon_top + 12.0f),
                          entry.enabled ? theme_.accent : theme_.text_muted, 1.3f);
        }
        renderer_.draw_text(entry.label,
                            D2D1::RectF(rect.left + 38.0f, row.top, row.right - 12.0f,
                                        row.bottom),
                            10.5f, DWRITE_FONT_WEIGHT_MEDIUM, color);
        y += menu_row_height_;
    }
    renderer_.pop_clip();
}

void MainWindow::PaintOptions() {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const D2D1_RECT_F options = OptionsRect();
    const D2D1_RECT_F header =
        D2D1::RectF(options.left, options.top, options.right,
                    std::min(options.bottom, options.top + ui::kOptionsHeaderHeight));
    if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.content)) {
        target->FillRoundedRectangle(D2D1::RoundedRect(options, 10.0f, 10.0f), fill);
    }
    if (ID2D1SolidColorBrush* border = renderer_.brush(theme_.border)) {
        target->DrawRoundedRectangle(
            D2D1::RoundedRect(
                D2D1::RectF(options.left + 0.5f, options.top + 0.5f, options.right - 0.5f,
                           options.bottom - 0.5f),
                10.0f, 10.0f),
            border, 1.0f);
    }
    const D2D1_RECT_F back = OptionsBackRect();
    if (hover_options_back_ || pressed_options_back_) {
        if (ID2D1SolidColorBrush* fill =
                renderer_.brush(pressed_options_back_ ? theme_.active : theme_.hover)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(back, 7.0f, 7.0f), fill);
        }
    }
    ui::draw_icon(renderer_, ui::Icon::ChevronLeft,
                  D2D1::RectF(back.left + 7.0f, back.top + 7.0f, back.right - 7.0f,
                              back.bottom - 7.0f),
                  hover_options_back_ || pressed_options_back_ ? theme_.text
                                                                : theme_.text_secondary,
                  1.35f);
    renderer_.draw_text(core::tr(L"Options"),
                        D2D1::RectF(back.right + 10.0f, header.top, header.right - 12.0f,
                                    header.bottom),
                        15.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text);
    if (ID2D1SolidColorBrush* line = renderer_.brush(theme_.border)) {
        target->DrawLine(D2D1::Point2F(options.left + 12.0f, header.bottom - 0.5f),
                         D2D1::Point2F(options.right - 12.0f, header.bottom - 0.5f), line, 1.0f);
    }

    const D2D1_RECT_F list = OptionsListRect();
    renderer_.push_clip(list);
    for (std::size_t index = 0; index < option_rows_.size(); ++index) {
        const D2D1_RECT_F rect = OptionsRowRect(index);
        if (rect.bottom <= list.top || rect.top >= list.bottom) {
            continue;
        }
        PaintOptionRow(option_rows_[index], index, rect);
    }
    renderer_.pop_clip();

    const int max_scroll = OptionsMaxScroll();
    if (max_scroll > 0) {
        float total = 0.0f;
        for (const OptionRow& row : option_rows_) {
            total += OptionRowHeight(row);
        }
        const D2D1_RECT_F track =
            D2D1::RectF(options.right - 9.0f, list.top + 4.0f, options.right - 5.0f,
                        list.bottom - 4.0f);
        const float track_height = ui::rect_height(track);
        if (track_height <= 0.0f) {
            return;
        }
        if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.hover)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(track, 2.0f, 2.0f), fill);
        }
        const float visible = ui::rect_height(list);
        const float thumb_height =
            std::clamp(ui::kScrollThumbMin, track_height * visible / std::max(total, 1.0f),
                       track_height);
        const float max_offset = std::max(0.0f, track_height - thumb_height);
        const float offset = max_offset * (static_cast<float>(options_scroll_) /
                                           static_cast<float>(max_scroll));
        const D2D1_RECT_F thumb =
            D2D1::RectF(track.left, track.top + offset, track.right, track.top + offset + thumb_height);
        if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.scrollbar)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(thumb, 2.0f, 2.0f), fill);
        }
    }
}

void MainWindow::PaintOptionRow(const OptionRow& row, std::size_t index, D2D1_RECT_F rect) {
    ID2D1HwndRenderTarget* target = renderer_.target();
    if (target == nullptr) {
        return;
    }
    const bool selected =
        static_cast<int>(index) == option_selected_ && focus_ == FocusTarget::Options;
    const bool hovered = static_cast<int>(index) == option_hover_;
    const bool pressed = static_cast<int>(index) == option_pressed_;
    const bool interactive = row.action != OptionAction::None || row.kind == OptionRow::Kind::Edit;
    const auto paint_row_background = [&] {
        if (!interactive) {
            return;
        }
        D2D1_COLOR_F fill_color{};
        bool filled = false;
        if (selected) {
            fill_color = theme_.selection;
            filled = true;
        } else if (pressed) {
            fill_color = theme_.active;
            filled = true;
        } else if (hovered && row.enabled) {
            fill_color = theme_.hover;
            filled = true;
        }
        if (filled) {
            if (ID2D1SolidColorBrush* fill = renderer_.brush(fill_color)) {
                target->FillRoundedRectangle(D2D1::RoundedRect(rect, 6.0f, 6.0f), fill);
            }
        }
    };
    const auto paint_focus_ring = [&] {
        if (!selected) {
            return;
        }
        if (ID2D1SolidColorBrush* ring = renderer_.brush(theme_.accent)) {
            target->DrawRoundedRectangle(
                D2D1::RoundedRect(
                    D2D1::RectF(rect.left + 1.0f, rect.top + 1.0f, rect.right - 1.0f,
                                rect.bottom - 1.0f),
                    6.0f, 6.0f),
                ring, 1.5f);
        }
    };

    if (row.kind == OptionRow::Kind::Heading) {
        renderer_.draw_tracked_text(
            row.label,
            D2D1::RectF(rect.left + 12.0f, rect.top + 4.0f, rect.right - 12.0f, rect.bottom),
            8.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, theme_.text_muted, 1.3f);
        return;
    }

    if (row.kind == OptionRow::Kind::Text) {
        if (row.action == OptionAction::None) {
            DrawTrimmed(row.label,
                        D2D1::RectF(rect.left + 12.0f, rect.top, rect.right - 12.0f, rect.bottom),
                        10.5f, DWRITE_FONT_WEIGHT_REGULAR, theme_.text_muted);
            return;
        }
        paint_row_background();
        const D2D1_COLOR_F primary = selected ? theme_.selection_text : theme_.text;
        const D2D1_RECT_F label_rect =
            D2D1::RectF(rect.left + 12.0f, rect.top, rect.right - 42.0f, rect.bottom);
        if (row.action == OptionAction::RemoveFolder) {
            DrawPathTrimmed(row.label, label_rect, 11.5f, DWRITE_FONT_WEIGHT_MEDIUM, primary);
        } else {
            DrawTrimmed(row.label, label_rect, 11.5f, DWRITE_FONT_WEIGHT_MEDIUM, primary);
        }
        const D2D1_RECT_F remove = option_remove_rect(rect);
        if (hovered || pressed || selected) {
            if (ID2D1SolidColorBrush* fill =
                    renderer_.brush(selected ? theme_.active
                                             : (pressed ? theme_.active : theme_.hover))) {
                target->FillRoundedRectangle(D2D1::RoundedRect(remove, 6.0f, 6.0f), fill);
            }
        }
        ui::draw_icon(renderer_, ui::Icon::Close,
                      D2D1::RectF(remove.left + 7.0f, remove.top + 7.0f, remove.right - 7.0f,
                                  remove.bottom - 7.0f),
                      selected ? theme_.selection_text : theme_.text_muted, 1.2f);
        paint_focus_ring();
        return;
    }

    if (row.kind == OptionRow::Kind::Edit) {
        const D2D1_RECT_F field =
            D2D1::RectF(rect.left + 2.0f, rect.top + 4.0f, rect.right - 2.0f, rect.bottom - 4.0f);
        if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.raised)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(field, 8.0f, 8.0f), fill);
        }
        const bool active_field = options_editing_ || selected;
        if (ID2D1SolidColorBrush* border =
                renderer_.brush(active_field ? theme_.accent : theme_.border)) {
            target->DrawRoundedRectangle(
                D2D1::RoundedRect(
                    D2D1::RectF(field.left + 0.5f, field.top + 0.5f, field.right - 0.5f,
                                field.bottom - 0.5f),
                    8.0f, 8.0f),
                border, active_field ? 1.5f : 1.0f);
        }
        const D2D1_RECT_F add = OptionsEditAddRect();
        const D2D1_RECT_F text_rect =
            D2D1::RectF(field.left + 12.0f, field.top, std::max(field.left + 14.0f, add.left - 8.0f),
                        field.bottom);
        if (options_edit_text_.empty()) {
            renderer_.draw_text(core::tr(L"Pattern like *.tmp or node_modules"), text_rect, 11.0f,
                                DWRITE_FONT_WEIGHT_REGULAR, theme_.text_muted);
        } else {
            const float available = std::max(1.0f, ui::rect_width(text_rect));
            const auto measure_prefix = [&](std::size_t end) {
                return renderer_.measure_text(std::wstring_view(options_edit_text_).substr(0, end),
                                              11.0f, DWRITE_FONT_WEIGHT_MEDIUM);
            };
            const std::size_t caret = std::min(options_edit_caret_, options_edit_text_.size());
            std::size_t start = 0;
            if (options_editing_) {
                while (start < caret &&
                       measure_prefix(caret) - measure_prefix(start) > available - 6.0f) {
                    ++start;
                }
            } else {
                while (start < options_edit_text_.size() &&
                       measure_prefix(options_edit_text_.size()) - measure_prefix(start) >
                           available - 6.0f) {
                    ++start;
                }
            }
            renderer_.push_clip(text_rect);
            renderer_.draw_text(std::wstring_view(options_edit_text_).substr(start), text_rect,
                                11.0f, DWRITE_FONT_WEIGHT_MEDIUM, theme_.text);
            if (options_editing_ && caret_visible_) {
                const float caret_x =
                    text_rect.left + measure_prefix(caret) - measure_prefix(start);
                if (ID2D1SolidColorBrush* caret_brush = renderer_.brush(theme_.text)) {
                    target->FillRectangle(
                        D2D1::RectF(caret_x, field.top + 7.0f, caret_x + 1.2f, field.bottom - 7.0f),
                        caret_brush);
                }
            }
            renderer_.pop_clip();
        }
        const bool add_enabled =
            !core::search::normalize_exclusion_pattern(options_edit_text_).empty();
        D2D1_COLOR_F add_fill = theme_.accent;
        D2D1_COLOR_F add_text = theme_.on_accent;
        if (!add_enabled) {
            add_fill = theme_.hover;
            add_text = theme_.text_muted;
        } else if (pressed_options_add_) {
            add_fill = theme_.accent_hover;
        } else if (hover_edit_add_) {
            add_fill = theme_.accent_hover;
        }
        if (ID2D1SolidColorBrush* fill = renderer_.brush(add_fill)) {
            target->FillRoundedRectangle(D2D1::RoundedRect(add, 6.0f, 6.0f), fill);
        }
        renderer_.draw_text(core::tr(L"Add"), add, 10.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, add_text,
                            DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }

    paint_row_background();
    const D2D1_COLOR_F primary =
        row.enabled ? (selected ? theme_.selection_text : theme_.text) : theme_.text_muted;
    const D2D1_COLOR_F secondary =
        row.enabled ? (selected ? theme_.selection_text_secondary : theme_.text_muted)
                    : theme_.text_muted;
    if (row.kind == OptionRow::Kind::Toggle) {
        DrawTrimmed(row.label,
                    D2D1::RectF(rect.left + 12.0f, rect.top, rect.right - 42.0f, rect.bottom),
                    11.5f, DWRITE_FONT_WEIGHT_MEDIUM, primary);
        const float top = rect.top + (ui::rect_height(rect) - ui::kOptionsControlSize) * 0.5f;
        const D2D1_RECT_F box = D2D1::RectF(rect.right - 14.0f - ui::kOptionsControlSize, top,
                                            rect.right - 14.0f, top + ui::kOptionsControlSize);
        if (row.checked) {
            if (ID2D1SolidColorBrush* fill = renderer_.brush(theme_.accent)) {
                target->FillRoundedRectangle(D2D1::RoundedRect(box, 4.0f, 4.0f), fill);
            }
            ui::draw_icon(renderer_, ui::Icon::Check,
                          D2D1::RectF(box.left + 3.5f, box.top + 3.5f, box.right - 3.5f,
                                      box.bottom - 3.5f),
                          theme_.on_accent, 1.6f);
        } else {
            if (ID2D1SolidColorBrush* border =
                    renderer_.brush(hovered ? theme_.border_strong : theme_.border)) {
                target->DrawRoundedRectangle(
                    D2D1::RoundedRect(
                        D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f,
                                    box.bottom - 0.5f),
                        4.0f, 4.0f),
                    border, 1.2f);
            }
        }
        paint_focus_ring();
        return;
    }

    const D2D1_RECT_F chevron =
        D2D1::RectF(rect.right - 14.0f - 12.0f, rect.top + (ui::rect_height(rect) - 12.0f) * 0.5f,
                    rect.right - 14.0f, rect.top + (ui::rect_height(rect) + 12.0f) * 0.5f);
    const float value_width =
        row.value.empty()
            ? 0.0f
            : renderer_.measure_text(row.value, 10.5f, DWRITE_FONT_WEIGHT_MEDIUM) + 6.0f;
    const float value_left = std::max(rect.left + 12.0f, chevron.left - 10.0f - value_width);
    DrawTrimmed(row.label,
                D2D1::RectF(rect.left + 12.0f, rect.top,
                            std::max(rect.left + 20.0f, value_left - 12.0f), rect.bottom),
                11.5f, DWRITE_FONT_WEIGHT_MEDIUM, primary);
    if (!row.value.empty()) {
        renderer_.draw_text(row.value,
                            D2D1::RectF(value_left, rect.top, chevron.left - 10.0f, rect.bottom),
                            10.5f, DWRITE_FONT_WEIGHT_MEDIUM, secondary,
                            DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    ui::draw_icon(renderer_, ui::Icon::ChevronRight, chevron,
                  selected ? theme_.selection_text_secondary : theme_.text_muted, 1.3f);
    paint_focus_ring();
}

bool MainWindow::StatusMessageActive() const {
    return !status_message_.empty() && GetTickCount() - status_message_at_ < 2800;
}

std::wstring MainWindow::DisplayedStatusText() const {
    return StatusMessageActive() ? status_message_ : StatusText();
}

std::wstring MainWindow::StatusText() const {
    using Phase = core::search::IndexProgress::Phase;
    const Phase phase = index_status_.phase;
    if (phase == Phase::Ready) {
        std::wstring source = core::tr(L"Ready");
        if (index_status_.source == core::search::IndexSource::Mft) {
            source = core::tr(L"MFT index");
        } else if (index_status_.source == core::search::IndexSource::Folders) {
            source = core::tr(L"Folder index");
        }
        std::wstring text =
            source + L"  ·  " + item_count_text(index_status_.files + index_status_.folders);
        if (index_status_.source == core::search::IndexSource::Folders &&
            !index_status_.live_updates) {
            text += L"  ·  " + core::tr(L"Refresh to see new files");
        }
        return text;
    }
    if (phase == Phase::WaitingForElevation) {
        return core::tr(L"Administrator access required");
    }
    std::wstring text = phase_text(phase);
    if (!index_status_.detail.empty() &&
        phase != core::search::IndexProgress::Phase::Error) {
        text += L"  ·  " + core::shorten_path(index_status_.detail, 54);
    } else if (phase == core::search::IndexProgress::Phase::Error &&
               !index_status_.detail.empty()) {
        text += L"  ·  " + index_status_.detail;
    }
    const std::uint64_t total = index_status_.files + index_status_.folders;
    if (total > 0) {
        text += L"  ·  " + item_count_text(total);
    }
    return text;
}

} // namespace uf::app

namespace uf::app {

void MainWindow::SetSearchText(std::wstring text) {
    text_ = std::move(text);
    caret_ = text_.size();
    selection_start_ = selection_end_ = caret_;
    caret_visible_ = true;
    if (text_.empty()) {
        KillTimer(window_, kSearchTimer);
        results_ = {};
        RebuildRows();
    } else {
        StartSearchTimer();
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::ClearSearch() {
    SetSearchText({});
    focus_ = FocusTarget::Search;
}

void MainWindow::StartSearchTimer() {
    if (window_ == nullptr) {
        return;
    }
    SetTimer(window_, kSearchTimer, 90, nullptr);
}

void MainWindow::SubmitSearch() {
    if (!search_engine_) {
        return;
    }
    if (text_.empty()) {
        results_ = {};
        RebuildRows();
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    search_engine_->Submit(text_, filter_, core::search::SortMode::Relevance, kResultLimit,
                           settings_.show_hidden, core::search::exclusion_rules(settings_));
}

void MainWindow::OnResults(SearchResults results) {
    if (results.generation < results_generation_) {
        return;
    }
    results_generation_ = results.generation;
    results_ = std::move(results);
    RebuildRows();
    if (menu_screenshot_pending_ && screen_ == Screen::Search) {
        for (std::size_t index = 0; index < rows_.size(); ++index) {
            if (!rows_[index].header) {
                menu_screenshot_pending_ = false;
                SelectRow(static_cast<int>(index));
                const D2D1_RECT_F rect = RowRect(index);
                OpenResultMenu(D2D1::Point2F(rect.left + 64.0f, rect.bottom - 4.0f));
                break;
            }
        }
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::RebuildRows() {
    const std::wstring keep = SelectedPath();
    items_.clear();
    rows_.clear();

    const auto add_recent = [&](std::size_t limit, bool folders_only, bool files_only) {
        std::size_t added = 0;
        std::unordered_set<std::wstring> seen;
        const core::search::ExclusionRules exclusions =
            core::search::exclusion_rules(settings_);
        for (const std::wstring& path : settings_.recent) {
            if (added >= limit) {
                break;
            }
            const DWORD attributes = GetFileAttributesW(path.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) {
                continue;
            }
            const bool folder = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if ((folders_only && !folder) || (files_only && folder)) {
                continue;
            }
            if (core::search::item_is_excluded(
                    file_name_of(path), path,
                    (attributes & FILE_ATTRIBUTE_HIDDEN) != 0,
                    (attributes & FILE_ATTRIBUTE_SYSTEM) != 0, exclusions)) {
                continue;
            }
            if (!seen.insert(core::search::fold_case(path)).second) {
                continue;
            }
            SearchResultItem item;
            item.name = file_name_of(path);
            item.path = path;
            item.location = parent_of(path);
            item.folder = folder;
            items_.push_back(std::move(item));
            ++added;
        }
    };

    const auto add_apps = [&](std::size_t limit) {
        const std::vector<core::search::AppEntry> apps = indexer_.apps().snapshot();
        std::size_t added = 0;
        for (const core::search::AppEntry& app : apps) {
            if (added >= limit) {
                break;
            }
            SearchResultItem item;
            item.name = app.name;
            item.path = app.shortcut;
            item.location = parent_of(app.shortcut);
            item.app_entry = true;
            item.app_target = app.target;
            items_.push_back(std::move(item));
            ++added;
        }
    };

    if (text_.empty()) {
        const bool only_apps = filter_ == Filter::Apps;
        const bool only_folders = filter_ == Filter::Folders;
        const bool only_files = filter_ == Filter::Files;
        if (!only_apps) {
            const std::size_t before = items_.size();
            add_recent(8, only_folders, only_files);
            if (items_.size() > before) {
                Row header;
                header.header = true;
                header.title = core::tr(L"Recent");
                rows_.push_back(std::move(header));
                for (std::size_t index = before; index < items_.size(); ++index) {
                    Row row;
                    row.item = index;
                    rows_.push_back(row);
                }
            }
        }
        if (!only_folders && !only_files) {
            const std::size_t before = items_.size();
            add_apps(10);
            if (items_.size() > before) {
                Row header;
                header.header = true;
                header.title = core::tr(L"Start Menu apps");
                rows_.push_back(std::move(header));
                for (std::size_t index = before; index < items_.size(); ++index) {
                    Row row;
                    row.item = index;
                    rows_.push_back(row);
                }
            }
        }
    } else {
        items_ = results_.items;
        rows_.reserve(items_.size());
        for (std::size_t index = 0; index < items_.size(); ++index) {
            Row row;
            row.item = index;
            rows_.push_back(row);
        }
    }

    last_index_revision_ = indexer_.revision();
    last_app_count_ = indexer_.apps().size();
    if (uia_ready_) {
        uia_.NotifyStructureChanged();
    }
    selected_row_ = -1;
    scroll_rows_ = 0;
    PreserveSelection(keep);
    if (selected_row_ < 0 && !rows_.empty()) {
        for (std::size_t index = 0; index < rows_.size(); ++index) {
            if (!rows_[index].header) {
                SelectRow(static_cast<int>(index));
                break;
            }
        }
    }
    if (selected_row_ < 0) {
        detail_ = {};
        detail_key_.clear();
    }
}

void MainWindow::PreserveSelection(std::wstring_view path) {
    if (!path.empty()) {
        for (std::size_t index = 0; index < rows_.size(); ++index) {
            const Row& row = rows_[index];
            if (row.header || row.item >= items_.size()) {
                continue;
            }
            if (same_text(items_[row.item].path, path)) {
                SelectRow(static_cast<int>(index));
                return;
            }
        }
    }
    selected_row_ = -1;
    detail_ = {};
    detail_key_.clear();
}

void MainWindow::SelectRow(int row) {
    if (row < 0 || static_cast<std::size_t>(row) >= rows_.size() ||
        rows_[static_cast<std::size_t>(row)].header) {
        return;
    }
    selected_row_ = row;
    EnsureSelectionVisible();
    UpdateDetail();
    if (uia_ready_) {
        uia_.NotifySelected(RowKey(static_cast<std::size_t>(row)));
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::MoveSelection(int delta) {
    if (rows_.empty()) {
        return;
    }
    int row = selected_row_;
    if (row < 0) {
        row = delta >= 0 ? -1 : static_cast<int>(rows_.size());
    }
    const int step = delta >= 0 ? 1 : -1;
    for (int remaining = std::abs(delta); remaining > 0; --remaining) {
        int next = row + step;
        while (next >= 0 && static_cast<std::size_t>(next) < rows_.size() &&
               rows_[static_cast<std::size_t>(next)].header) {
            next += step;
        }
        if (next < 0 || static_cast<std::size_t>(next) >= rows_.size()) {
            break;
        }
        row = next;
    }
    if (row >= 0 && static_cast<std::size_t>(row) < rows_.size() &&
        !rows_[static_cast<std::size_t>(row)].header) {
        focus_ = FocusTarget::Results;
        SelectRow(row);
    }
}

void MainWindow::EnsureSelectionVisible() {
    if (selected_row_ < 0) {
        return;
    }
    const int visible =
        std::max(1, static_cast<int>(ui::rect_height(ListBodyRect()) / ui::kRowHeight));
    const int max_scroll = std::max(0, static_cast<int>(rows_.size()) - visible);
    if (selected_row_ < scroll_rows_) {
        scroll_rows_ = selected_row_;
    } else if (selected_row_ >= scroll_rows_ + visible) {
        scroll_rows_ = selected_row_ - visible + 1;
    }
    scroll_rows_ = std::clamp(scroll_rows_, 0, max_scroll);
}

const SearchResultItem* MainWindow::SelectedItem() const {
    if (selected_row_ < 0 || static_cast<std::size_t>(selected_row_) >= rows_.size()) {
        return nullptr;
    }
    const Row& row = rows_[static_cast<std::size_t>(selected_row_)];
    if (row.header || row.item >= items_.size()) {
        return nullptr;
    }
    return &items_[row.item];
}

std::wstring MainWindow::SelectedPath() const {
    const SearchResultItem* item = SelectedItem();
    return item != nullptr ? item->path : std::wstring();
}

void MainWindow::ActivateSelected(bool reveal, bool properties, bool keep_open) {
    const SearchResultItem* item = SelectedItem();
    if (item == nullptr) {
        return;
    }
    const std::wstring shortcut = item->path;
    std::wstring opened = item->app_entry && !item->app_target.empty() ? item->app_target
                                                                       : item->path;
    bool ok = false;
    if (reveal) {
        ok = platform::reveal_in_explorer(item->path);
    } else if (properties) {
        ok = platform::show_properties(item->path);
    } else {
        ok = platform::shell_open(opened);
    }
    if (!ok) {
        if (reveal) {
            ShowStatus(core::tr(L"Windows could not show this item in Explorer."));
        } else if (properties) {
            ShowStatus(core::tr(L"Windows could not show the properties."));
        } else {
            ShowStatus(core::tr(L"Windows could not open this item."));
        }
        return;
    }
    RememberRecent(shortcut);
    if (!keep_open && !reveal && !properties) {
        HideToTray();
    }
}

void MainWindow::RememberRecent(const std::wstring& path) {
    if (path.empty()) {
        return;
    }
    auto& recent = settings_.recent;
    recent.erase(std::remove_if(recent.begin(), recent.end(),
                                [&](const std::wstring& item) {
                                    return same_text(item, path);
                                }),
                 recent.end());
    recent.insert(recent.begin(), path);
    if (recent.size() > 12) {
        recent.resize(12);
    }
    core::save_settings(settings_path_, settings_);
}

void MainWindow::UpdateDetail() {
    const SearchResultItem* item = SelectedItem();
    if (item == nullptr) {
        detail_ = {};
        detail_key_.clear();
        return;
    }
    const std::wstring key = (item->app_entry ? L"A:" : L"F:") + item->path;
    if (key == detail_key_ && detail_.valid) {
        return;
    }
    detail_key_ = key;
    detail_ = {};
    detail_.valid = true;
    detail_.app = item->app_entry;
    detail_.folder = item->folder;
    detail_.name = item->name;
    detail_.location = item->location;
    detail_.path = item->path;
    detail_.target = item->app_target;

    WIN32_FILE_ATTRIBUTE_DATA data{};
    const bool present = GetFileAttributesExW(item->path.c_str(), GetFileExInfoStandard, &data) !=
                         FALSE;
    if (present) {
        detail_.folder = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (!detail_.folder) {
            const std::uint64_t size =
                (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32U) | data.nFileSizeLow;
            detail_.size = core::format_file_size(size);
        }
        detail_.modified = core::format_relative_time(data.ftLastWriteTime);
    }

    if (item->app_entry) {
        detail_.kind = core::tr(L"App");
    } else {
        SHFILEINFOW info{};
        if (present && SHGetFileInfoW(item->path.c_str(), data.dwFileAttributes, &info,
                                      sizeof(info), SHGFI_TYPENAME) != 0 &&
            info.szTypeName[0] != L'\0') {
            detail_.kind = info.szTypeName;
        } else {
            detail_.kind = detail_.folder ? core::tr(L"Folder") : core::tr(L"File");
        }
    }
}

void MainWindow::HandleChar(wchar_t character) {
    if (menu_open_ || character < 32 || character == 127) {
        return;
    }
    if (screen_ == Screen::Options) {
        if (!options_editing_) {
            if (option_selected_ < 0 ||
                static_cast<std::size_t>(option_selected_) >= option_rows_.size() ||
                option_rows_[static_cast<std::size_t>(option_selected_)].kind !=
                    OptionRow::Kind::Edit) {
                return;
            }
            BeginPatternEdit();
        }
        if (options_edit_text_.size() < 260) {
            options_edit_text_.insert(options_edit_caret_, 1, character);
            ++options_edit_caret_;
        }
        caret_visible_ = true;
        focus_ = FocusTarget::Options;
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    if (control && !alt) {
        return;
    }
    if (focus_ != FocusTarget::Search) {
        focus_ = FocusTarget::Search;
    }
    InsertText(std::wstring(1, character));
}

bool MainWindow::HandleKeyDown(WPARAM key) {
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;

    if (menu_open_) {
        if (key == VK_ESCAPE) {
            CloseMenu();
            return true;
        }
        if (key == VK_DOWN || key == VK_UP) {
            const int direction = key == VK_DOWN ? 1 : -1;
            int index = menu_hover_;
            for (std::size_t attempts = 0; attempts < menu_entries_.size(); ++attempts) {
                index += direction;
                if (index < 0) {
                    index = static_cast<int>(menu_entries_.size()) - 1;
                } else if (static_cast<std::size_t>(index) >= menu_entries_.size()) {
                    index = 0;
                }
                const MenuEntry& entry = menu_entries_[static_cast<std::size_t>(index)];
                if (!entry.separator && !entry.heading && entry.enabled) {
                    menu_hover_ = index;
                    break;
                }
            }
            InvalidateRect(window_, nullptr, FALSE);
            return true;
        }
        if (key == VK_RETURN && menu_hover_ >= 0 &&
            static_cast<std::size_t>(menu_hover_) < menu_entries_.size()) {
            const MenuCommand command = menu_entries_[static_cast<std::size_t>(menu_hover_)].command;
            CloseMenu();
            RunMenuCommand(command);
            return true;
        }
        return true;
    }

    if (screen_ == Screen::Options) {
        return HandleOptionsKey(key, shift, control);
    }

    if (key == VK_ESCAPE) {
        if (HasSelection()) {
            caret_ = std::min(selection_start_, selection_end_);
            selection_start_ = selection_end_ = caret_;
            InvalidateRect(window_, nullptr, FALSE);
        } else if (!text_.empty()) {
            ClearSearch();
        } else {
            HideToTray();
        }
        return true;
    }

    if (control) {
        if (key >= '1' && key <= '4') {
            filter_ = static_cast<Filter>(key - '1');
            focus_ = FocusTarget::Search;
            if (text_.empty()) {
                RebuildRows();
            } else {
                SubmitSearch();
            }
            InvalidateRect(window_, nullptr, FALSE);
            return true;
        }
        if (key == 'A') {
            SelectAll();
            return true;
        }
        if (key == 'C') {
            if (shift) {
                const SearchResultItem* item = SelectedItem();
                if (item != nullptr) {
                    platform::copy_text_to_clipboard(window_, item->path);
                    ShowStatus(core::tr(L"The path was copied."));
                }
            } else {
                CopySelection();
            }
            return true;
        }
        if (key == 'X') {
            CutSelection();
            return true;
        }
        if (key == 'V') {
            PasteClipboard();
            return true;
        }
        if (key == 'R') {
            indexer_.Reindex(settings_);
            ShowStatus(core::tr(L"Refreshing the index…"));
            if (!text_.empty()) {
                SubmitSearch();
            }
            return true;
        }
        if (key == 'H' && shift) {
            settings_.show_hidden = !settings_.show_hidden;
            core::save_settings(settings_path_, settings_);
            if (!text_.empty()) {
                SubmitSearch();
            } else {
                RebuildRows();
            }
            InvalidateRect(window_, nullptr, FALSE);
            return true;
        }
        if (key == VK_OEM_COMMA) {
            OpenOptions();
            return true;
        }
    }

    if ((key == VK_APPS || (key == VK_F10 && shift)) && SelectedItem() != nullptr) {
        focus_ = FocusTarget::Results;
        const D2D1_RECT_F rect = RowRect(static_cast<std::size_t>(selected_row_));
        OpenResultMenu(D2D1::Point2F(rect.left + 40.0f, rect.bottom - 4.0f));
        return true;
    }

    if (key == VK_TAB) {
        int next = static_cast<int>(filter_);
        next = shift ? (next + 3) % 4 : (next + 1) % 4;
        filter_ = static_cast<Filter>(next);
        if (text_.empty()) {
            RebuildRows();
        } else {
            SubmitSearch();
        }
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    }

    if (key == VK_DOWN || key == VK_UP) {
        MoveSelection(key == VK_DOWN ? 1 : -1);
        return true;
    }
    if (key == VK_NEXT || key == VK_PRIOR) {
        const int visible =
            std::max(1, static_cast<int>(ui::rect_height(ListBodyRect()) / ui::kRowHeight));
        MoveSelection(key == VK_NEXT ? visible : -visible);
        return true;
    }
    if (key == VK_RETURN) {
        if (SelectedItem() == nullptr && !rows_.empty()) {
            MoveSelection(1);
        }
        if (SelectedItem() != nullptr) {
            ActivateSelected(control, false, shift);
        }
        return true;
    }
    if (key == VK_F5) {
        indexer_.Reindex(settings_);
        ShowStatus(core::tr(L"Refreshing the index…"));
        return true;
    }

    if (key == VK_LEFT || key == VK_RIGHT) {
        if (focus_ != FocusTarget::Search) {
            focus_ = FocusTarget::Search;
            caret_ = std::min(caret_, text_.size());
            caret_visible_ = true;
            InvalidateRect(window_, nullptr, FALSE);
            return true;
        }
    }
    if (focus_ == FocusTarget::Search &&
        (key == VK_LEFT || key == VK_RIGHT || key == VK_HOME || key == VK_END ||
         key == VK_BACK || key == VK_DELETE)) {
        if (HandleEditingKey(key, shift, control)) {
            return true;
        }
    }
    if (key == VK_HOME || key == VK_END) {
        if (focus_ == FocusTarget::Results && !rows_.empty()) {
            MoveSelection(key == VK_HOME ? -static_cast<int>(rows_.size())
                                         : static_cast<int>(rows_.size()));
            return true;
        }
    }
    return false;
}

bool MainWindow::HandleEditingKey(WPARAM key, bool shift, bool control) {
    const std::size_t begin = std::min(selection_start_, selection_end_);
    const std::size_t end = std::max(selection_start_, selection_end_);
    const bool selection = begin != end;

    if (key == VK_BACK) {
        if (selection) {
            DeleteSelection();
        } else if (caret_ > 0) {
            text_.erase(caret_ - 1, 1);
            --caret_;
            selection_start_ = selection_end_ = caret_;
            StartSearchTimer();
            caret_visible_ = true;
            InvalidateRect(window_, nullptr, FALSE);
        }
        return true;
    }
    if (key == VK_DELETE) {
        if (selection) {
            DeleteSelection();
        } else if (caret_ < text_.size()) {
            text_.erase(caret_, 1);
            selection_start_ = selection_end_ = caret_;
            StartSearchTimer();
            caret_visible_ = true;
            InvalidateRect(window_, nullptr, FALSE);
        }
        return true;
    }
    if (key == VK_HOME || key == VK_END) {
        const std::size_t target = key == VK_HOME ? 0 : text_.size();
        MoveCaret(target, shift);
        return true;
    }
    if (key == VK_LEFT || key == VK_RIGHT) {
        std::size_t target = caret_;
        const int direction = key == VK_LEFT ? -1 : 1;
        if (selection && !shift) {
            target = key == VK_LEFT ? begin : end;
        } else if (direction < 0) {
            target = caret_;
            while (target > 0) {
                --target;
                const wchar_t character = text_[target];
                if (!control || !iswalnum(character)) {
                    break;
                }
            }
        } else {
            target = caret_;
            while (target < text_.size()) {
                const wchar_t character = text_[target];
                ++target;
                if (!control || !iswalnum(character)) {
                    break;
                }
            }
        }
        MoveCaret(target, shift);
        return true;
    }
    return false;
}

void MainWindow::OpenOptions() {
    if (screen_ == Screen::Options) {
        return;
    }
    CloseMenu();
    screen_ = Screen::Options;
    focus_ = FocusTarget::Options;
    options_editing_ = false;
    options_edit_text_.clear();
    options_edit_caret_ = 0;
    options_scroll_ = 0;
    option_selected_ = -1;
    option_hover_ = -1;
    option_pressed_ = -1;
    hover_options_back_ = false;
    pressed_options_back_ = false;
    hover_edit_add_ = false;
    pressed_options_add_ = false;
    hover_row_ = -1;
    hover_chip_ = -1;
    hover_clear_ = false;
    hover_action_ = -1;
    RebuildOptions();
    InvalidateRect(window_, nullptr, FALSE);
    if (uia_ready_) {
        uia_.NotifyStructureChanged();
    }
}

void MainWindow::CloseOptions() {
    if (screen_ != Screen::Options) {
        return;
    }
    options_editing_ = false;
    options_edit_text_.clear();
    options_edit_caret_ = 0;
    option_hover_ = -1;
    hover_options_back_ = false;
    pressed_options_back_ = false;
    hover_edit_add_ = false;
    pressed_options_add_ = false;
    screen_ = Screen::Search;
    focus_ = FocusTarget::Search;
    caret_visible_ = true;
    InvalidateRect(window_, nullptr, FALSE);
    if (uia_ready_) {
        uia_.NotifyStructureChanged();
    }
}

void MainWindow::RebuildOptions() {
    std::wstring keep_key;
    if (option_selected_ >= 0 &&
        static_cast<std::size_t>(option_selected_) < option_rows_.size()) {
        keep_key = option_rows_[static_cast<std::size_t>(option_selected_)].key;
    }
    option_rows_.clear();
    const auto add_heading = [&](std::wstring label) {
        OptionRow row;
        row.kind = OptionRow::Kind::Heading;
        row.label = std::move(label);
        row.key = L"options.heading." + std::to_wstring(option_rows_.size());
        option_rows_.push_back(std::move(row));
    };
    const auto add_text = [&](std::wstring label) {
        OptionRow row;
        row.kind = OptionRow::Kind::Text;
        row.label = std::move(label);
        row.key = L"options.text." + std::to_wstring(item_identity(row.label));
        option_rows_.push_back(std::move(row));
    };
    const auto add_action = [&](OptionAction action, std::wstring label, std::wstring value = {}) {
        OptionRow row;
        row.kind = OptionRow::Kind::Action;
        row.action = action;
        row.label = std::move(label);
        row.value = std::move(value);
        row.key = L"options.action." + std::to_wstring(static_cast<int>(action));
        option_rows_.push_back(std::move(row));
    };
    const auto add_toggle = [&](OptionAction action, std::wstring label, bool checked) {
        OptionRow row;
        row.kind = OptionRow::Kind::Toggle;
        row.action = action;
        row.label = std::move(label);
        row.checked = checked;
        row.key = L"options.toggle." + std::to_wstring(static_cast<int>(action));
        option_rows_.push_back(std::move(row));
    };
    const auto add_remove = [&](OptionAction action, const std::wstring& value, int index) {
        OptionRow row;
        row.kind = OptionRow::Kind::Text;
        row.action = action;
        row.label = value;
        row.value = value;
        row.index = index;
        const std::wstring folded =
            action == OptionAction::RemoveFolder
                ? core::search::normalize_exclusion_folder(value)
                : core::search::normalize_exclusion_pattern(value);
        row.key = L"options.remove." + std::to_wstring(static_cast<int>(action)) + L"." +
                  std::to_wstring(item_identity(folded));
        option_rows_.push_back(std::move(row));
    };

    add_heading(core::tr(L"Index"));
    add_action(OptionAction::CycleIndex, core::tr(L"Index source"),
               index_mode_label(settings_.index_mode));
    add_text(StatusText());
    add_action(OptionAction::Reindex, core::tr(L"Reindex"));
    if (!platform::is_elevated()) {
        add_action(OptionAction::RestartElevated, core::tr(L"Restart elevated"));
    }

    add_heading(core::tr(L"Exclusions"));
    add_text(core::tr(L"Excluded items are skipped when indexing and left out of results."));
    add_toggle(OptionAction::ToggleExcludeHidden, core::tr(L"Exclude hidden items"),
               settings_.exclude_hidden);
    add_toggle(OptionAction::ToggleExcludeSystem, core::tr(L"Exclude system items"),
               settings_.exclude_system);
    add_heading(core::tr(L"Excluded folders"));
    if (settings_.excluded_folders.empty()) {
        add_text(core::tr(L"No excluded folders"));
    } else {
        for (std::size_t index = 0; index < settings_.excluded_folders.size(); ++index) {
            add_remove(OptionAction::RemoveFolder, settings_.excluded_folders[index],
                       static_cast<int>(index));
        }
    }
    add_action(OptionAction::AddFolder, core::tr(L"Add folder…"));
    add_heading(core::tr(L"Excluded patterns"));
    if (settings_.excluded_patterns.empty()) {
        add_text(core::tr(L"No excluded patterns"));
    } else {
        for (std::size_t index = 0; index < settings_.excluded_patterns.size(); ++index) {
            add_remove(OptionAction::RemovePattern, settings_.excluded_patterns[index],
                       static_cast<int>(index));
        }
    }
    {
        OptionRow row;
        row.kind = OptionRow::Kind::Edit;
        row.action = OptionAction::AddPattern;
        row.label = core::tr(L"Add pattern");
        row.key = L"options.edit.pattern";
        row.help = core::tr(L"Pattern like *.tmp or node_modules");
        option_rows_.push_back(std::move(row));
    }

    add_heading(core::tr(L"Results"));
    add_toggle(OptionAction::ToggleShowHidden, core::tr(L"Show hidden items"),
               settings_.show_hidden);
    add_heading(core::tr(L"Appearance"));
    add_action(OptionAction::CycleTheme, core::tr(L"Theme"),
               theme_mode_label(settings_.theme));
    add_action(OptionAction::CycleLanguage, core::tr(L"Language"),
               language_mode_label(settings_.language));
    add_heading(core::tr(L"Window"));
    add_toggle(OptionAction::ToggleOnTop, core::tr(L"Always on top"), settings_.always_on_top);
    add_toggle(OptionAction::ToggleHideOnFocus, core::tr(L"Hide when focus is lost"),
               settings_.hide_on_focus_loss);
    add_toggle(OptionAction::ToggleSignin, core::tr(L"Open at sign-in"), settings_.open_at_signin);

    const auto selectable = [](const OptionRow& row) {
        return row.enabled &&
               (row.action != OptionAction::None || row.kind == OptionRow::Kind::Edit);
    };
    option_selected_ = -1;
    if (!keep_key.empty()) {
        for (std::size_t index = 0; index < option_rows_.size(); ++index) {
            if (option_rows_[index].key == keep_key && selectable(option_rows_[index])) {
                option_selected_ = static_cast<int>(index);
                break;
            }
        }
    }
    if (option_selected_ < 0) {
        for (std::size_t index = 0; index < option_rows_.size(); ++index) {
            if (selectable(option_rows_[index])) {
                option_selected_ = static_cast<int>(index);
                break;
            }
        }
    }
    if (option_hover_ >= static_cast<int>(option_rows_.size())) {
        option_hover_ = -1;
    }
    if (option_pressed_ >= static_cast<int>(option_rows_.size())) {
        option_pressed_ = -1;
    }
    options_scroll_ = std::clamp(options_scroll_, 0, OptionsMaxScroll());
}

void MainWindow::MoveOptionsSelection(int delta) {
    if (option_rows_.empty() || delta == 0) {
        return;
    }
    const auto selectable = [](const OptionRow& row) {
        return row.enabled &&
               (row.action != OptionAction::None || row.kind == OptionRow::Kind::Edit);
    };
    const int count = static_cast<int>(option_rows_.size());
    int index = option_selected_;
    if (index < 0 || index >= count) {
        index = delta >= 0 ? -1 : count;
    }
    const int step = delta >= 0 ? 1 : -1;
    for (int remaining = std::abs(delta); remaining > 0; --remaining) {
        int next = index;
        bool found = false;
        while (true) {
            next += step;
            if (next < 0 || next >= count) {
                break;
            }
            if (selectable(option_rows_[static_cast<std::size_t>(next)])) {
                found = true;
                break;
            }
        }
        if (!found) {
            break;
        }
        index = next;
    }
    if (index >= 0 && index < count && selectable(option_rows_[static_cast<std::size_t>(index)])) {
        option_selected_ = index;
        focus_ = FocusTarget::Options;
        EnsureOptionsVisible();
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void MainWindow::EnsureOptionsVisible() {
    if (option_selected_ < 0 ||
        static_cast<std::size_t>(option_selected_) >= option_rows_.size()) {
        return;
    }
    float offset = 0.0f;
    for (int index = 0; index < option_selected_; ++index) {
        offset += OptionRowHeight(option_rows_[static_cast<std::size_t>(index)]);
    }
    const float height = OptionRowHeight(option_rows_[static_cast<std::size_t>(option_selected_)]);
    const float list_height = ui::rect_height(OptionsListRect());
    const float top = offset - static_cast<float>(options_scroll_);
    if (top < 0.0f) {
        options_scroll_ = static_cast<int>(offset);
    } else if (top + height > list_height) {
        options_scroll_ =
            static_cast<int>(std::ceil(offset + height - list_height));
    }
    options_scroll_ = std::clamp(options_scroll_, 0, OptionsMaxScroll());
}

bool MainWindow::AddExcludedFolder(std::wstring path) {
    std::wstring cleaned = clean_folder_path(path);
    const std::wstring normalized = core::search::normalize_exclusion_folder(cleaned);
    if (normalized.empty()) {
        ShowStatus(core::tr(L"The folder path is not valid."));
        return false;
    }
    for (const std::wstring& existing : settings_.excluded_folders) {
        if (core::search::normalize_exclusion_folder(existing) == normalized) {
            ShowStatus(core::tr(L"That folder is already excluded."));
            return false;
        }
    }
    if (settings_.excluded_folders.size() >= 32) {
        ShowStatus(core::tr(L"The exclusion limit was reached."));
        return false;
    }
    settings_.excluded_folders.push_back(std::move(cleaned));
    core::save_settings(settings_path_, settings_);
    RebuildOptions();
    return true;
}

bool MainWindow::AddExcludedPattern(std::wstring pattern) {
    const std::wstring normalized = core::search::normalize_exclusion_pattern(pattern);
    if (normalized.empty()) {
        ShowStatus(core::tr(L"Use a name pattern such as *.tmp or node_modules."));
        return false;
    }
    for (const std::wstring& existing : settings_.excluded_patterns) {
        if (core::search::normalize_exclusion_pattern(existing) == normalized) {
            ShowStatus(core::tr(L"That pattern is already excluded."));
            return false;
        }
    }
    if (settings_.excluded_patterns.size() >= 32) {
        ShowStatus(core::tr(L"The exclusion limit was reached."));
        return false;
    }
    settings_.excluded_patterns.push_back(normalized);
    core::save_settings(settings_path_, settings_);
    RebuildOptions();
    return true;
}

void MainWindow::ApplyExclusionChange() {
    core::save_settings(settings_path_, settings_);
    indexer_.Reindex(settings_);
    ShowStatus(core::tr(L"Exclusion updated. Refreshing the index…"));
    if (!text_.empty()) {
        SubmitSearch();
    } else {
        RebuildRows();
    }
    RebuildOptions();
    InvalidateRect(window_, nullptr, FALSE);
    if (uia_ready_) {
        uia_.NotifyStructureChanged();
    }
}

void MainWindow::BeginPatternEdit() {
    for (std::size_t index = 0; index < option_rows_.size(); ++index) {
        if (option_rows_[index].kind != OptionRow::Kind::Edit) {
            continue;
        }
        if (!options_editing_) {
            options_editing_ = true;
            options_edit_caret_ = options_edit_text_.size();
        }
        option_selected_ = static_cast<int>(index);
        focus_ = FocusTarget::Options;
        caret_visible_ = true;
        EnsureOptionsVisible();
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
}

void MainWindow::CommitPatternEdit() {
    if (!options_editing_ && options_edit_text_.empty()) {
        return;
    }
    if (core::search::normalize_exclusion_pattern(options_edit_text_).empty()) {
        CancelPatternEdit();
        return;
    }
    if (!AddExcludedPattern(options_edit_text_)) {
        return;
    }
    options_editing_ = false;
    options_edit_text_.clear();
    options_edit_caret_ = 0;
    ApplyExclusionChange();
}

void MainWindow::CancelPatternEdit() {
    if (!options_editing_) {
        return;
    }
    options_editing_ = false;
    options_edit_text_.clear();
    options_edit_caret_ = 0;
    InvalidateRect(window_, nullptr, FALSE);
}

bool MainWindow::HandleOptionsEditKey(WPARAM key, bool shift, bool control) {
    (void)shift;
    if (!options_editing_) {
        return false;
    }
    switch (key) {
    case VK_ESCAPE:
        CancelPatternEdit();
        return true;
    case VK_RETURN:
        CommitPatternEdit();
        return true;
    case VK_BACK:
        if (options_edit_caret_ > 0) {
            options_edit_text_.erase(options_edit_caret_ - 1, 1);
            --options_edit_caret_;
        }
        caret_visible_ = true;
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    case VK_DELETE:
        if (options_edit_caret_ < options_edit_text_.size()) {
            options_edit_text_.erase(options_edit_caret_, 1);
        }
        caret_visible_ = true;
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    case VK_LEFT:
        if (options_edit_caret_ > 0) {
            --options_edit_caret_;
        }
        caret_visible_ = true;
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    case VK_RIGHT:
        if (options_edit_caret_ < options_edit_text_.size()) {
            ++options_edit_caret_;
        }
        caret_visible_ = true;
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    case VK_HOME:
        options_edit_caret_ = 0;
        caret_visible_ = true;
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    case VK_END:
        options_edit_caret_ = options_edit_text_.size();
        caret_visible_ = true;
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    case 'V':
        if (control) {
            std::wstring pasted;
            if (OpenClipboard(window_) != FALSE) {
                if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
                    if (const auto* data = static_cast<const wchar_t*>(GlobalLock(handle))) {
                        for (const wchar_t* cursor = data; *cursor != L'\0'; ++cursor) {
                            if (*cursor >= 32 && *cursor != 127) {
                                pasted.push_back(*cursor);
                            }
                        }
                        GlobalUnlock(handle);
                    }
                }
                CloseClipboard();
            }
            if (!pasted.empty() && options_edit_text_.size() < 260) {
                if (options_edit_text_.size() + pasted.size() > 260) {
                    pasted.resize(260 - options_edit_text_.size());
                }
                options_edit_text_.insert(options_edit_caret_, pasted);
                options_edit_caret_ += pasted.size();
                caret_visible_ = true;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return true;
        }
        return false;
    default:
        return false;
    }
}

bool MainWindow::HandleOptionsKey(WPARAM key, bool shift, bool control) {
    if (options_editing_) {
        HandleOptionsEditKey(key, shift, control);
        return true;
    }
    const int count = static_cast<int>(option_rows_.size());
    const int visible =
        std::max(1, static_cast<int>(ui::rect_height(OptionsListRect()) / ui::kOptionsRowHeight));
    switch (key) {
    case VK_ESCAPE:
        CloseOptions();
        return true;
    case VK_UP:
        MoveOptionsSelection(-1);
        return true;
    case VK_DOWN:
        MoveOptionsSelection(1);
        return true;
    case VK_TAB:
        MoveOptionsSelection(shift ? -1 : 1);
        return true;
    case VK_PRIOR:
        MoveOptionsSelection(-visible);
        return true;
    case VK_NEXT:
        MoveOptionsSelection(visible);
        return true;
    case VK_HOME:
        MoveOptionsSelection(-count);
        return true;
    case VK_END:
        MoveOptionsSelection(count);
        return true;
    case VK_RETURN:
    case VK_SPACE:
        if (option_selected_ >= 0 && option_selected_ < count) {
            const OptionRow row = option_rows_[static_cast<std::size_t>(option_selected_)];
            if (row.kind == OptionRow::Kind::Edit) {
                BeginPatternEdit();
            } else if (row.enabled && row.action != OptionAction::None) {
                InvokeOptionAction(row);
            }
        }
        return true;
    case VK_DELETE:
        if (option_selected_ >= 0 && option_selected_ < count) {
            const OptionRow row = option_rows_[static_cast<std::size_t>(option_selected_)];
            if (row.enabled && (row.action == OptionAction::RemoveFolder ||
                                row.action == OptionAction::RemovePattern)) {
                InvokeOptionAction(row);
            }
        }
        return true;
    case VK_F5:
        indexer_.Reindex(settings_);
        ShowStatus(core::tr(L"Refreshing the index…"));
        RebuildOptions();
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    default:
        break;
    }
    if (control && key == 'R') {
        indexer_.Reindex(settings_);
        ShowStatus(core::tr(L"Refreshing the index…"));
        RebuildOptions();
        InvalidateRect(window_, nullptr, FALSE);
        return true;
    }
    return true;
}

void MainWindow::InvokeOptionAction(const OptionRow& row) {
    const OptionAction action = row.action;
    const int index = row.index;
    switch (action) {
    case OptionAction::Back:
        CloseOptions();
        return;
    case OptionAction::CycleIndex:
        settings_.index_mode = settings_.index_mode == core::IndexMode::Auto
                                   ? core::IndexMode::Mft
                                   : (settings_.index_mode == core::IndexMode::Mft
                                          ? core::IndexMode::Folders
                                          : core::IndexMode::Auto);
        indexer_.Reindex(settings_);
        ShowStatus(core::tr(L"Refreshing the index…"));
        if (!text_.empty()) {
            SubmitSearch();
        }
        break;
    case OptionAction::Reindex:
        indexer_.Reindex(settings_);
        ShowStatus(core::tr(L"Refreshing the index…"));
        if (!text_.empty()) {
            SubmitSearch();
        }
        break;
    case OptionAction::RestartElevated:
        if (platform::relaunch_elevated(L"--takeover")) {
            quitting_ = true;
            DestroyWindow(window_);
            window_ = nullptr;
            return;
        }
        ShowStatus(core::tr(L"The app could not restart as administrator."));
        return;
    case OptionAction::ToggleExcludeHidden:
        settings_.exclude_hidden = !settings_.exclude_hidden;
        ApplyExclusionChange();
        return;
    case OptionAction::ToggleExcludeSystem:
        settings_.exclude_system = !settings_.exclude_system;
        ApplyExclusionChange();
        return;
    case OptionAction::ToggleShowHidden:
        settings_.show_hidden = !settings_.show_hidden;
        if (!text_.empty()) {
            SubmitSearch();
        } else {
            RebuildRows();
        }
        break;
    case OptionAction::AddFolder: {
        ComPtr<IFileOpenDialog> dialog;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(dialog.GetAddressOf()))) &&
            dialog) {
            DWORD dialog_options = 0;
            if (SUCCEEDED(dialog->GetOptions(&dialog_options))) {
                dialog->SetOptions(dialog_options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
                                   FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
            }
            dialog->SetTitle(core::tr(L"Choose a folder to exclude").c_str());
            if (SUCCEEDED(dialog->Show(window_))) {
                ComPtr<IShellItem> item;
                if (SUCCEEDED(dialog->GetResult(item.GetAddressOf())) && item) {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) &&
                        path != nullptr) {
                        std::wstring selected(path);
                        CoTaskMemFree(path);
                        if (AddExcludedFolder(std::move(selected))) {
                            ApplyExclusionChange();
                        }
                    }
                }
            }
        }
        return;
    }
    case OptionAction::RemoveFolder:
        if (index >= 0 &&
            static_cast<std::size_t>(index) < settings_.excluded_folders.size()) {
            settings_.excluded_folders.erase(settings_.excluded_folders.begin() + index);
            ApplyExclusionChange();
        }
        return;
    case OptionAction::RemovePattern:
        if (index >= 0 &&
            static_cast<std::size_t>(index) < settings_.excluded_patterns.size()) {
            settings_.excluded_patterns.erase(settings_.excluded_patterns.begin() + index);
            ApplyExclusionChange();
        }
        return;
    case OptionAction::AddPattern:
    case OptionAction::CommitPattern:
        BeginPatternEdit();
        return;
    case OptionAction::CycleTheme:
        settings_.theme = settings_.theme == core::ThemeMode::System
                              ? core::ThemeMode::Dark
                              : (settings_.theme == core::ThemeMode::Dark
                                     ? core::ThemeMode::Light
                                     : core::ThemeMode::System);
        ApplyTheme();
        break;
    case OptionAction::CycleLanguage:
        settings_.language = settings_.language == core::Language::System
                                 ? core::Language::English
                                 : (settings_.language == core::Language::English
                                        ? core::Language::Spanish
                                        : core::Language::System);
        ApplyLanguage();
        break;
    case OptionAction::ToggleOnTop:
        settings_.always_on_top = !settings_.always_on_top;
        SetWindowPos(window_, settings_.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        break;
    case OptionAction::ToggleHideOnFocus:
        settings_.hide_on_focus_loss = !settings_.hide_on_focus_loss;
        break;
    case OptionAction::ToggleSignin: {
        const bool wanted = !settings_.open_at_signin;
        if (platform::set_open_at_signin(wanted)) {
            settings_.open_at_signin = wanted;
        } else {
            ShowStatus(core::tr(L"Windows could not update the sign-in setting."));
        }
        break;
    }
    case OptionAction::None:
    default:
        return;
    }
    core::save_settings(settings_path_, settings_);
    if (screen_ == Screen::Options) {
        RebuildOptions();
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void MainWindow::InsertText(std::wstring_view text) {
    if (text.empty()) {
        return;
    }
    std::wstring filtered;
    filtered.reserve(text.size());
    for (wchar_t character : text) {
        if (character == L'\r' || character == L'\n' || character == L'\t') {
            filtered.push_back(L' ');
        } else if (character >= 32 && character != 127) {
            filtered.push_back(character);
        }
    }
    if (filtered.empty()) {
        return;
    }
    if (HasSelection()) {
        const std::size_t begin = std::min(selection_start_, selection_end_);
        const std::size_t end = std::max(selection_start_, selection_end_);
        text_.erase(begin, end - begin);
        caret_ = begin;
        selection_start_ = selection_end_ = caret_;
    }
    text_.insert(caret_, filtered);
    caret_ += filtered.size();
    selection_start_ = selection_end_ = caret_;
    focus_ = FocusTarget::Search;
    caret_visible_ = true;
    StartSearchTimer();
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::DeleteSelection() {
    if (!HasSelection()) {
        return;
    }
    const std::size_t begin = std::min(selection_start_, selection_end_);
    const std::size_t end = std::max(selection_start_, selection_end_);
    text_.erase(begin, end - begin);
    caret_ = begin;
    selection_start_ = selection_end_ = caret_;
    StartSearchTimer();
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::CopySelection() {
    std::wstring value;
    if (HasSelection()) {
        const std::size_t begin = std::min(selection_start_, selection_end_);
        const std::size_t end = std::max(selection_start_, selection_end_);
        value = text_.substr(begin, end - begin);
    } else {
        value = text_;
    }
    if (!value.empty()) {
        platform::copy_text_to_clipboard(window_, value);
    }
}

void MainWindow::CutSelection() {
    if (!HasSelection()) {
        return;
    }
    const std::size_t begin = std::min(selection_start_, selection_end_);
    const std::size_t end = std::max(selection_start_, selection_end_);
    platform::copy_text_to_clipboard(window_, std::wstring_view(text_).substr(begin, end - begin));
    DeleteSelection();
}

void MainWindow::PasteClipboard() {
    if (OpenClipboard(window_) == FALSE) {
        return;
    }
    std::wstring text;
    if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* data = static_cast<const wchar_t*>(GlobalLock(handle))) {
            text = data;
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    InsertText(text);
}

void MainWindow::SelectAll() {
    selection_start_ = 0;
    selection_end_ = text_.size();
    caret_ = text_.size();
    focus_ = FocusTarget::Search;
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::MoveCaret(std::size_t position, bool extend) {
    position = std::min(position, text_.size());
    if (extend) {
        if (!HasSelection()) {
            selection_start_ = caret_;
        }
        caret_ = position;
        selection_end_ = caret_;
    } else {
        caret_ = position;
        selection_start_ = selection_end_ = caret_;
    }
    caret_visible_ = true;
    InvalidateRect(window_, nullptr, FALSE);
}

bool MainWindow::HasSelection() const {
    return selection_start_ != selection_end_;
}

std::size_t MainWindow::CaretFromPoint(float x) const {
    const D2D1_RECT_F rect = SearchRect();
    const float left = rect.left + ui::kSearchTextLeft;
    float best_distance = std::abs(x - left);
    std::size_t best = 0;
    for (std::size_t index = 1; index <= text_.size(); ++index) {
        const float width = renderer_.measure_text(std::wstring_view(text_).substr(0, index),
                                                   12.5f, DWRITE_FONT_WEIGHT_MEDIUM);
        const float distance = std::abs(x - (left + width));
        if (distance < best_distance) {
            best_distance = distance;
            best = index;
        }
    }
    return best;
}

void MainWindow::ShowStatus(std::wstring text) {
    status_message_ = std::move(text);
    status_message_at_ = GetTickCount();
    if (uia_ready_) {
        uia_.NotifyLiveRegion(L"status");
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::RefreshStatus() {
    const core::search::IndexProgress previous = index_status_;
    index_status_ = indexer_.status();
    if (!status_message_.empty() && GetTickCount() - status_message_at_ > 2800) {
        status_message_.clear();
        InvalidateRect(window_, nullptr, FALSE);
    }
    const std::uint64_t revision = indexer_.revision();
    const std::size_t apps = indexer_.apps().size();
    if (revision != last_index_revision_ || apps != last_app_count_) {
        last_index_revision_ = revision;
        last_app_count_ = apps;
        if (screen_ == Screen::Options) {
            RebuildOptions();
        }
        if (text_.empty()) {
            RebuildRows();
        } else {
            // The first keystroke can land before the cache finishes loading or
            // while a scan is still filling the index; refresh against the new
            // revision so results are never left stale.
            SubmitSearch();
        }
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    if (progress_changed(previous, index_status_)) {
        if (screen_ == Screen::Options) {
            RebuildOptions();
        }
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void MainWindow::ApplyTheme() {
    const bool dark = UseDarkTheme();
    theme_ = ui::make_theme(!dark, platform::system_uses_high_contrast());
    if (window_ != nullptr) {
        BOOL value = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(window_, 20, &value, sizeof(value));
        const int corner = 2;
        DwmSetWindowAttribute(window_, 33, &corner, sizeof(corner));
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::ApplyLanguage() {
    core::set_language(EffectiveLanguage());
    if (initialized_) {
        RebuildRows();
        RebuildOptions();
        InvalidateRect(window_, nullptr, FALSE);
        if (uia_ready_) {
            uia_.NotifyStructureChanged();
        }
    }
}

bool MainWindow::UseDarkTheme() const {
    switch (EffectiveTheme()) {
    case core::ThemeMode::Dark:
        return true;
    case core::ThemeMode::Light:
        return false;
    case core::ThemeMode::System:
    default:
        return !platform::system_uses_light_theme();
    }
}

core::ThemeMode MainWindow::EffectiveTheme() const {
    if (options_.force_dark) {
        return core::ThemeMode::Dark;
    }
    if (options_.force_light) {
        return core::ThemeMode::Light;
    }
    return settings_.theme;
}

core::Language MainWindow::EffectiveLanguage() const {
    if (options_.force_english) {
        return core::Language::English;
    }
    if (options_.force_spanish) {
        return core::Language::Spanish;
    }
    return settings_.language;
}

RECT MainWindow::RestorePlacement() {
    UINT dpi = dpi_override_ > 0.0f ? static_cast<UINT>(dpi_override_) : GetDpiForSystem();
    if (dpi == 0) {
        dpi = 96;
    }
    int width = MulDiv(settings_.window_width, static_cast<int>(dpi), 96);
    int height = MulDiv(settings_.window_height, static_cast<int>(dpi), 96);
    width = std::max(width, MulDiv(static_cast<int>(ui::kLauncherMinWidth),
                                   static_cast<int>(dpi), 96));
    height = std::max(height, MulDiv(static_cast<int>(ui::kLauncherMinHeight),
                                     static_cast<int>(dpi), 96));

    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &monitor);
    RECT result{};
    result.left = monitor.rcWork.left + ((monitor.rcWork.right - monitor.rcWork.left) - width) / 2;
    result.top = monitor.rcWork.top + ((monitor.rcWork.bottom - monitor.rcWork.top) - height) / 2;
    if (settings_.has_window_position) {
        result.left = settings_.window_x;
        result.top = settings_.window_y;
        RECT candidate{ result.left, result.top, result.left + width, result.top + height };
        const HMONITOR nearest = MonitorFromRect(&candidate, MONITOR_DEFAULTTONEAREST);
        MONITORINFO target{};
        target.cbSize = sizeof(target);
        if (GetMonitorInfoW(nearest, &target) != FALSE) {
            monitor = target;
        }
    }
    width = std::min(width, static_cast<int>(monitor.rcWork.right - monitor.rcWork.left));
    height = std::min(height, static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top));
    result.left = std::clamp(result.left, monitor.rcWork.left, monitor.rcWork.right - width);
    result.top = std::clamp(result.top, monitor.rcWork.top, monitor.rcWork.bottom - height);
    result.right = result.left + width;
    result.bottom = result.top + height;
    return result;
}

void MainWindow::ClampWindowToWorkArea() {
    if (window_ == nullptr || IsZoomed(window_) != FALSE) {
        return;
    }
    RECT rect{};
    GetWindowRect(window_, &rect);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor);
    const int width = std::min(static_cast<int>(rect.right - rect.left),
                               static_cast<int>(monitor.rcWork.right - monitor.rcWork.left));
    const int height = std::min(static_cast<int>(rect.bottom - rect.top),
                                static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top));
    int left = rect.left;
    int top = rect.top;
    left = std::clamp(left, static_cast<int>(monitor.rcWork.left),
                      static_cast<int>(monitor.rcWork.right) - width);
    top = std::clamp(top, static_cast<int>(monitor.rcWork.top),
                     static_cast<int>(monitor.rcWork.bottom) - height);
    if (left != rect.left || top != rect.top || width != rect.right - rect.left ||
        height != rect.bottom - rect.top) {
        SetWindowPos(window_, nullptr, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void MainWindow::SaveSettings() {
    if (window_ != nullptr && dpi_override_ <= 0.0f && IsWindowVisible(window_) != FALSE &&
        IsIconic(window_) == FALSE && IsZoomed(window_) == FALSE) {
        RECT rect{};
        if (GetWindowRect(window_, &rect) != FALSE) {
            UINT dpi = GetDpiForWindow(window_);
            if (dpi == 0) {
                dpi = 96;
            }
            settings_.has_window_position = true;
            settings_.window_x = rect.left;
            settings_.window_y = rect.top;
            settings_.window_width =
                std::clamp(MulDiv(rect.right - rect.left, 96, static_cast<int>(dpi)), 720, 6000);
            settings_.window_height =
                std::clamp(MulDiv(rect.bottom - rect.top, 96, static_cast<int>(dpi)), 480, 4000);
        }
    }
    core::save_settings(settings_path_, settings_);
}

void MainWindow::ShowLauncher() {
    if (window_ == nullptr) {
        return;
    }
    if (IsIconic(window_) != FALSE) {
        ShowWindow(window_, SW_RESTORE);
    } else {
        ShowWindow(window_, SW_SHOW);
    }
    ClampWindowToWorkArea();
    SetForegroundWindow(window_);
    SetFocus(window_);
    focus_ = FocusTarget::Search;
    caret_ = std::min(caret_, text_.size());
    selection_start_ = selection_end_ = caret_;
    caret_visible_ = true;
    active_ = true;
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::HideToTray() {
    if (window_ == nullptr || quitting_ || screenshot_pending_) {
        return;
    }
    ShowWindow(window_, SW_HIDE);
    active_ = false;
    if (!tray_hint_shown_ && tray_added_) {
        tray_hint_shown_ = true;
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = window_;
        data.uID = kTrayId;
        data.uFlags = NIF_INFO;
        data.dwInfoFlags = NIIF_INFO;
        lstrcpynW(data.szInfoTitle, core::tr(L"Unforgettable Search").c_str(),
                  static_cast<int>(std::size(data.szInfoTitle)));
        lstrcpynW(data.szInfo,
                  core::tr(L"Unforgettable Search will keep running in the notification area.")
                      .c_str(),
                  static_cast<int>(std::size(data.szInfo)));
        Shell_NotifyIconW(NIM_MODIFY, &data);
    }
    SaveSettings();
}

void MainWindow::ToggleLauncher() {
    if (window_ == nullptr) {
        return;
    }
    if (IsWindowVisible(window_) != FALSE && active_) {
        HideToTray();
    } else {
        ShowLauncher();
    }
}

void MainWindow::AddTrayIcon() {
    if (window_ == nullptr || tray_added_) {
        return;
    }
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window_;
    data.uID = kTrayId;
    data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    data.uCallbackMessage = kTrayMessage;
    data.hIcon = tray_icon_ != nullptr ? tray_icon_ : icon_;
    lstrcpynW(data.szTip, core::tr(L"Unforgettable Search").c_str(),
              static_cast<int>(std::size(data.szTip)));
    tray_added_ = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
}

void MainWindow::RemoveTrayIcon() {
    if (window_ == nullptr || !tray_added_) {
        return;
    }
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window_;
    data.uID = kTrayId;
    Shell_NotifyIconW(NIM_DELETE, &data);
    tray_added_ = false;
}

void MainWindow::ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) {
        return;
    }
    AppendMenuW(menu, MF_STRING, kMenuShow, core::tr(L"Show window").c_str());
    AppendMenuW(menu, MF_STRING, kMenuReindex, core::tr(L"Reindex").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, core::tr(L"Exit").c_str());
    POINT point{};
    GetCursorPos(&point);
    SetForegroundWindow(window_);
    const UINT command =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, point.x, point.y, 0,
                       window_, nullptr);
    DestroyMenu(menu);
    PostMessageW(window_, WM_NULL, 0, 0);
    if (command == kMenuShow) {
        ShowLauncher();
    } else if (command == kMenuReindex) {
        indexer_.Reindex(settings_);
        ShowStatus(core::tr(L"Refreshing the index…"));
        if (!text_.empty()) {
            SubmitSearch();
        }
    } else if (command == kMenuExit) {
        quitting_ = true;
        DestroyWindow(window_);
        window_ = nullptr;
    }
}

void MainWindow::AddHotkey() {
    if (window_ == nullptr || hotkey_registered_) {
        return;
    }
    hotkey_registered_ =
        RegisterHotKey(window_, kHotkeyId, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_SPACE) != FALSE;
}

void MainWindow::RemoveHotkey() {
    if (window_ != nullptr && hotkey_registered_) {
        UnregisterHotKey(window_, kHotkeyId);
    }
    hotkey_registered_ = false;
}

void MainWindow::CloseMenu() {
    if (!menu_open_) {
        return;
    }
    menu_open_ = false;
    menu_hover_ = -1;
    if (uia_ready_) {
        uia_.NotifyStructureChanged();
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::BuildResultMenu() {
    menu_entries_.clear();
    menu_target_path_.clear();
    menu_target_name_.clear();
    menu_target_folder_ = false;
    menu_target_app_ = false;
    const SearchResultItem* item = SelectedItem();
    if (item == nullptr) {
        return;
    }
    menu_target_path_ = item->path;
    menu_target_name_ = item->name;
    menu_target_folder_ = item->folder;
    menu_target_app_ = item->app_entry;
    const auto add = [&](MenuCommand command, std::wstring label, bool enabled = true) {
        MenuEntry entry;
        entry.command = command;
        entry.label = std::move(label);
        entry.enabled = enabled;
        menu_entries_.push_back(std::move(entry));
    };
    const auto separator = [&] {
        MenuEntry entry;
        entry.separator = true;
        menu_entries_.push_back(entry);
    };
    add(MenuCommand::OpenSelected,
        item->app_entry ? core::tr(L"Run app")
                        : (item->folder ? core::tr(L"Open folder") : core::tr(L"Open file")));
    add(MenuCommand::RevealSelected, core::tr(L"Reveal in Explorer"));
    separator();
    add(MenuCommand::CopySelectedPath, core::tr(L"Copy path"));
    add(MenuCommand::CopySelectedName, core::tr(L"Copy name"));
    separator();
    add(MenuCommand::ExcludeSelectedFolder,
        item->folder ? core::tr(L"Exclude this folder") : core::tr(L"Exclude parent folder"),
        !item->app_entry);
    const std::wstring extension = extension_of(item->name);
    add(MenuCommand::ExcludeSelectedExtension,
        extension.empty() ? core::tr(L"Exclude this extension")
                          : core::tr(L"Exclude {} files", { L"*." + extension }),
        !item->folder && !item->app_entry && !extension.empty());
    separator();
    add(MenuCommand::PropertiesSelected, core::tr(L"Properties"));
}

void MainWindow::OpenResultMenu(D2D1_POINT_2F anchor) {
    BuildResultMenu();
    if (menu_entries_.empty()) {
        return;
    }
    menu_context_ = true;
    menu_anchor_ = anchor;
    menu_row_height_ = ui::kMenuRowHeight;
    menu_heading_height_ = ui::kMenuHeadingHeight;
    float max_width = 0.0f;
    for (const MenuEntry& entry : menu_entries_) {
        if (entry.separator || entry.heading) {
            continue;
        }
        max_width = std::max(max_width,
                             renderer_.measure_text(entry.label, 10.5f, DWRITE_FONT_WEIGHT_MEDIUM));
    }
    menu_width_ = std::clamp(max_width + 38.0f + 16.0f, ui::kMenuMinWidth, ui::kMenuMaxWidth);
    menu_open_ = true;
    menu_hover_ = -1;
    for (std::size_t index = 0; index < menu_entries_.size(); ++index) {
        if (!menu_entries_[index].separator && !menu_entries_[index].heading &&
            menu_entries_[index].enabled) {
            menu_hover_ = static_cast<int>(index);
            break;
        }
    }
    if (uia_ready_) {
        uia_.NotifyStructureChanged();
    }
    InvalidateRect(window_, nullptr, FALSE);
}

bool MainWindow::MenuHitTest(float x, float y, std::size_t& index) const {
    const D2D1_RECT_F rect = MenuRect();
    if (!ui::contains(rect, x, y)) {
        return false;
    }
    float top = rect.top + ui::kMenuPadding;
    for (std::size_t entry_index = 0; entry_index < menu_entries_.size(); ++entry_index) {
        const MenuEntry& entry = menu_entries_[entry_index];
        float height = menu_row_height_;
        if (entry.heading) {
            height = menu_heading_height_;
        } else if (entry.separator) {
            height = ui::kMenuSeparator;
        }
        if (y >= top && y < top + height) {
            if (entry.heading || entry.separator || !entry.enabled) {
                return false;
            }
            index = entry_index;
            return true;
        }
        top += height;
    }
    return false;
}

void MainWindow::RunMenuCommand(MenuCommand command) {
    switch (command) {
    case MenuCommand::OpenSelected:
        ActivateSelected(false, false, false);
        break;
    case MenuCommand::RevealSelected:
        ActivateSelected(true, false, false);
        break;
    case MenuCommand::CopySelectedPath: {
        const SearchResultItem* item = SelectedItem();
        if (item != nullptr) {
            platform::copy_text_to_clipboard(window_, item->path);
            ShowStatus(core::tr(L"The path was copied."));
        }
        break;
    }
    case MenuCommand::CopySelectedName: {
        const SearchResultItem* item = SelectedItem();
        if (item != nullptr) {
            platform::copy_text_to_clipboard(window_, item->name);
            ShowStatus(core::tr(L"The name was copied."));
        }
        break;
    }
    case MenuCommand::ExcludeSelectedFolder: {
        if (menu_target_app_ || menu_target_path_.empty()) {
            break;
        }
        const std::wstring folder =
            menu_target_folder_ ? menu_target_path_ : parent_of(menu_target_path_);
        if (!folder.empty() && AddExcludedFolder(folder)) {
            ApplyExclusionChange();
        }
        break;
    }
    case MenuCommand::ExcludeSelectedExtension: {
        if (menu_target_app_ || menu_target_folder_) {
            break;
        }
        const std::wstring extension = extension_of(menu_target_name_);
        if (!extension.empty() && AddExcludedPattern(L"*." + extension)) {
            ApplyExclusionChange();
        }
        break;
    }
    case MenuCommand::PropertiesSelected:
        ActivateSelected(false, true, false);
        break;
    case MenuCommand::None:
    default:
        break;
    }
    core::save_settings(settings_path_, settings_);
    InvalidateRect(window_, nullptr, FALSE);
}

void MainWindow::UiaInvoke(std::wstring_view key) {
    if (key == L"settings") {
        if (screen_ == Screen::Options) {
            CloseOptions();
        } else {
            OpenOptions();
        }
    } else if (key == L"options.back") {
        CloseOptions();
    } else if (key == L"options.edit.add") {
        CommitPatternEdit();
    } else if (key == L"options.edit.pattern") {
        BeginPatternEdit();
    } else if (key.rfind(L"menu.", 0) == 0) {
        const std::wstring_view rest = key.substr(5);
        const std::size_t dot = rest.find(L'.');
        if (dot != std::wstring_view::npos && dot > 0) {
            const std::wstring index_text(rest.substr(0, dot));
            wchar_t* end = nullptr;
            const unsigned long index = std::wcstoul(index_text.c_str(), &end, 10);
            if (end != index_text.c_str() && *end == L'\0' && menu_open_ &&
                static_cast<std::size_t>(index) < menu_entries_.size()) {
                const MenuEntry entry = menu_entries_[static_cast<std::size_t>(index)];
                if (!entry.separator && !entry.heading && entry.enabled &&
                    entry.command != MenuCommand::None && window_ != nullptr) {
                    // Run after the UIA Invoke call returns so the menu item stays
                    // available for the duration of the provider callback.
                    PostMessageW(window_, kUiMenuCommandMessage,
                                 static_cast<WPARAM>(static_cast<int>(entry.command)), 0);
                }
            }
        }
    } else if (key.rfind(L"options.", 0) == 0) {
        std::wstring_view row_key = key;
        const auto strip_suffix = [&](std::wstring_view suffix) {
            if (row_key.size() > suffix.size() &&
                row_key.substr(row_key.size() - suffix.size()) == suffix) {
                row_key = row_key.substr(0, row_key.size() - suffix.size());
            }
        };
        strip_suffix(L".remove");
        strip_suffix(L".label");
        for (std::size_t index = 0; index < option_rows_.size(); ++index) {
            if (option_rows_[index].key == row_key && option_rows_[index].enabled) {
                const OptionRow row = option_rows_[index];
                if (row.kind == OptionRow::Kind::Edit) {
                    option_selected_ = static_cast<int>(index);
                    BeginPatternEdit();
                } else if (row.action != OptionAction::None) {
                    InvokeOptionAction(row);
                }
                break;
            }
        }
    } else if (key == L"search") {
        focus_ = FocusTarget::Search;
        SetFocus(window_);
        InvalidateRect(window_, nullptr, FALSE);
    } else if (key == L"title.minimize" || key == L"title.close") {
        HideToTray();
    } else if (key == L"title.maximize") {
        ShowWindow(window_, IsZoomed(window_) != FALSE ? SW_RESTORE : SW_MAXIMIZE);
    } else if (key == L"detail.open") {
        ActivateSelected(false, false, true);
    } else if (key == L"detail.reveal") {
        ActivateSelected(true, false, true);
    } else if (key == L"detail.properties") {
        ActivateSelected(false, true, true);
    } else if (key.rfind(L"chip.", 0) == 0) {
        const int index = _wtoi(std::wstring(key.substr(5)).c_str());
        if (index >= 0 && index < 4) {
            filter_ = static_cast<Filter>(index);
            if (text_.empty()) {
                RebuildRows();
            } else {
                SubmitSearch();
            }
            InvalidateRect(window_, nullptr, FALSE);
        }
    } else if (key.rfind(L"row.", 0) == 0) {
        const int index = RowForUiaKey(key);
        if (index >= 0) {
            SelectRow(index);
            ActivateSelected(false, false, false);
        }
    }
}

void MainWindow::UiaFocus(std::wstring_view key) {
    if (key == L"search") {
        focus_ = FocusTarget::Search;
        SetFocus(window_);
        InvalidateRect(window_, nullptr, FALSE);
    } else if (key.rfind(L"row.", 0) == 0) {
        const int index = RowForUiaKey(key);
        if (index >= 0) {
            focus_ = FocusTarget::Results;
            SelectRow(index);
        }
    } else if (key.rfind(L"options.", 0) == 0 && screen_ == Screen::Options) {
        if (key == L"options.edit.pattern") {
            BeginPatternEdit();
            return;
        }
        std::wstring_view row_key = key;
        const auto strip_suffix = [&](std::wstring_view suffix) {
            if (row_key.size() > suffix.size() &&
                row_key.substr(row_key.size() - suffix.size()) == suffix) {
                row_key = row_key.substr(0, row_key.size() - suffix.size());
            }
        };
        strip_suffix(L".remove");
        strip_suffix(L".label");
        if (key == L"options.edit.add") {
            row_key = L"options.edit.pattern";
        }
        for (std::size_t index = 0; index < option_rows_.size(); ++index) {
            if (option_rows_[index].key == row_key) {
                option_selected_ = static_cast<int>(index);
                focus_ = FocusTarget::Options;
                EnsureOptionsVisible();
                InvalidateRect(window_, nullptr, FALSE);
                break;
            }
        }
    } else if (key.rfind(L"chip.", 0) == 0) {
        UiaInvoke(key);
    } else if (key.rfind(L"menu.", 0) == 0 && menu_open_) {
        const std::wstring_view rest = key.substr(5);
        const std::size_t dot = rest.find(L'.');
        if (dot != std::wstring_view::npos && dot > 0) {
            const std::wstring index_text(rest.substr(0, dot));
            wchar_t* end = nullptr;
            const unsigned long index = std::wcstoul(index_text.c_str(), &end, 10);
            if (end != index_text.c_str() && *end == L'\0' &&
                static_cast<std::size_t>(index) < menu_entries_.size()) {
                const MenuEntry& entry = menu_entries_[static_cast<std::size_t>(index)];
                if (!entry.separator && !entry.heading && entry.enabled) {
                    menu_hover_ = static_cast<int>(index);
                    focus_ = FocusTarget::Results;
                    InvalidateRect(window_, nullptr, FALSE);
                }
            }
        }
    }
}

void MainWindow::UiaSetText(std::wstring_view key, std::wstring_view text) {
    if (key == L"options.edit.pattern") {
        if (screen_ != Screen::Options) {
            return;
        }
        std::wstring value;
        for (wchar_t character : text) {
            if (character >= 32 && character != 127) {
                value.push_back(character);
            }
        }
        if (value.size() > 260) {
            value.resize(260);
        }
        options_edit_text_ = std::move(value);
        options_edit_caret_ = options_edit_text_.size();
        options_editing_ = true;
        caret_visible_ = true;
        focus_ = FocusTarget::Options;
        for (std::size_t index = 0; index < option_rows_.size(); ++index) {
            if (option_rows_[index].kind == OptionRow::Kind::Edit) {
                option_selected_ = static_cast<int>(index);
                break;
            }
        }
        EnsureOptionsVisible();
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    if (key != L"search") {
        return;
    }
    SetSearchText(std::wstring(text));
    KillTimer(window_, kSearchTimer);
    SubmitSearch();
}

std::wstring MainWindow::RowKey(std::size_t row) const {
    if (row >= rows_.size() || rows_[row].header || rows_[row].item >= items_.size()) {
        return {};
    }
    return L"row." + std::to_wstring(row) + L"." +
           std::to_wstring(item_identity(items_[rows_[row].item].path));
}

int MainWindow::RowForUiaKey(std::wstring_view key) const {
    if (key.rfind(L"row.", 0) != 0) {
        return -1;
    }
    const std::wstring_view rest = key.substr(4);
    const std::size_t dot = rest.find(L'.');
    if (dot == std::wstring_view::npos || dot == 0 || dot + 1 >= rest.size()) {
        return -1;
    }
    const std::wstring row_text(rest.substr(0, dot));
    wchar_t* end = nullptr;
    const unsigned long long row = std::wcstoull(row_text.c_str(), &end, 10);
    if (end == row_text.c_str() || *end != L'\0' || row >= rows_.size()) {
        return -1;
    }
    const std::wstring id_text(rest.substr(dot + 1));
    const unsigned long long id = std::wcstoull(id_text.c_str(), &end, 10);
    if (end == id_text.c_str() || *end != L'\0') {
        return -1;
    }
    const Row& candidate = rows_[static_cast<std::size_t>(row)];
    if (candidate.header || candidate.item >= items_.size() ||
        item_identity(items_[candidate.item].path) != id) {
        return -1;
    }
    return static_cast<int>(row);
}

std::vector<ui::UiaElement> MainWindow::UiaSnapshot() {
    std::vector<ui::UiaElement> elements;
    const float scale = DipScale();
    POINT origin{ 0, 0 };
    if (window_ != nullptr) {
        ClientToScreen(window_, &origin);
    }
    const auto screen_rect = [&](D2D1_RECT_F rect) {
        RECT result{};
        result.left = origin.x + static_cast<LONG>(std::lround(rect.left * scale));
        result.top = origin.y + static_cast<LONG>(std::lround(rect.top * scale));
        result.right = origin.x + static_cast<LONG>(std::lround(rect.right * scale));
        result.bottom = origin.y + static_cast<LONG>(std::lround(rect.bottom * scale));
        return result;
    };
    const auto add = [&](std::wstring key, std::wstring name, ui::UiaRole role,
                         D2D1_RECT_F rect) -> ui::UiaElement* {
        if (ui::rect_width(rect) <= 0.0f || ui::rect_height(rect) <= 0.0f) {
            return nullptr;
        }
        ui::UiaElement element;
        element.key = std::move(key);
        element.name = std::move(name);
        element.role = role;
        element.bounds = screen_rect(rect);
        elements.push_back(std::move(element));
        return &elements.back();
    };

    if (screen_ == Screen::Options) {
        add(L"options.back", core::tr(L"Back"), ui::UiaRole::Button, OptionsBackRect());
        const D2D1_RECT_F list = OptionsListRect();
        for (std::size_t index = 0; index < option_rows_.size(); ++index) {
            const D2D1_RECT_F rect = OptionsRowRect(index);
            if (rect.bottom <= list.top || rect.top >= list.bottom) {
                continue;
            }
            const OptionRow& row = option_rows_[index];
            const bool selected =
                static_cast<int>(index) == option_selected_ && focus_ == FocusTarget::Options;
            if (row.kind == OptionRow::Kind::Heading) {
                if (ui::UiaElement* element =
                        add(row.key, row.label, ui::UiaRole::Text, rect)) {
                    element->focusable = false;
                }
            } else if (row.kind == OptionRow::Kind::Text) {
                if (row.action == OptionAction::None) {
                    if (ui::UiaElement* element =
                            add(row.key, row.label, ui::UiaRole::Text, rect)) {
                        element->focusable = false;
                    }
                } else {
                    if (ui::UiaElement* element =
                            add(row.key + L".label", row.label, ui::UiaRole::Text, rect)) {
                        element->focusable = false;
                    }
                    if (ui::UiaElement* element =
                            add(row.key + L".remove", core::tr(L"Remove"), ui::UiaRole::Button,
                                option_remove_rect(rect))) {
                        element->help = row.label;
                        element->enabled = row.enabled;
                        element->has_focus = selected;
                    }
                }
            } else if (row.kind == OptionRow::Kind::Edit) {
                const D2D1_RECT_F field =
                    D2D1::RectF(rect.left + 2.0f, rect.top + 4.0f, rect.right - 2.0f,
                                rect.bottom - 4.0f);
                if (ui::UiaElement* element =
                        add(L"options.edit.pattern", core::tr(L"Add pattern"), ui::UiaRole::Edit,
                            field)) {
                    element->text = options_edit_text_;
                    element->help = row.help;
                    element->has_focus = selected;
                }
                const bool add_enabled =
                    !core::search::normalize_exclusion_pattern(options_edit_text_).empty();
                if (ui::UiaElement* element =
                        add(L"options.edit.add", core::tr(L"Add"), ui::UiaRole::Button,
                            OptionsEditAddRect())) {
                    element->enabled = add_enabled;
                    element->help = core::tr(L"Add pattern");
                }
            } else if (row.kind == OptionRow::Kind::Toggle) {
                if (ui::UiaElement* element =
                        add(row.key, row.label, ui::UiaRole::Toggle, rect)) {
                    element->toggled = row.checked;
                    element->enabled = row.enabled;
                    element->has_focus = selected;
                }
            } else {
                const std::wstring name =
                    row.value.empty() ? row.label : row.label + L": " + row.value;
                if (ui::UiaElement* element =
                        add(row.key, name, ui::UiaRole::Button, rect)) {
                    element->enabled = row.enabled;
                    element->help = row.value;
                    element->has_focus = selected;
                }
            }
        }
    } else {
        if (ui::UiaElement* search = add(L"search", core::tr(L"Search"), ui::UiaRole::Edit,
                                         SearchRect())) {
            search->text = text_;
            search->has_focus = focus_ == FocusTarget::Search;
            search->help = core::tr(L"Search by name, extension or path");
        }
        static const wchar_t* const chip_labels[] = { L"All", L"Files", L"Folders", L"Apps" };
        for (std::size_t index = 0; index < 4; ++index) {
            if (ui::UiaElement* chip =
                    add(L"chip." + std::to_wstring(index), core::tr(chip_labels[index]),
                        ui::UiaRole::TabItem, ChipRect(index))) {
                chip->selected = static_cast<std::size_t>(filter_) == index;
                chip->help = core::tr(L"Filter");
            }
        }

        const D2D1_RECT_F body = ListBodyRect();
        const int visible =
            std::max(1, static_cast<int>(ui::rect_height(body) / ui::kRowHeight));
        const int first = std::max(0, scroll_rows_);
        const int last = std::min(static_cast<int>(rows_.size()), first + visible);
        for (int row = first; row < last; ++row) {
            const Row& item_row = rows_[static_cast<std::size_t>(row)];
            if (item_row.header || item_row.item >= items_.size()) {
                continue;
            }
            const SearchResultItem& item = items_[item_row.item];
            if (ui::UiaElement* element =
                    add(RowKey(static_cast<std::size_t>(row)), item.name,
                        ui::UiaRole::ListItem, RowRect(static_cast<std::size_t>(row)))) {
                element->selected = row == selected_row_;
                element->has_focus = row == selected_row_ && focus_ == FocusTarget::Results;
                element->help = item.location;
                element->position = static_cast<int>(item_row.item + 1);
                element->size = static_cast<int>(items_.size());
            }
        }
        if (detail_.valid && DetailVisible()) {
            add(L"detail.open", detail_.app ? core::tr(L"Run app") : core::tr(L"Open"),
                ui::UiaRole::Button, DetailActionRect(0));
            add(L"detail.reveal", core::tr(L"Reveal in Explorer"), ui::UiaRole::Button,
                DetailActionRect(1));
            add(L"detail.properties", core::tr(L"Properties"), ui::UiaRole::Button,
                DetailActionRect(2));
        }
    }

    add(L"settings", core::tr(L"Settings"), ui::UiaRole::Button, GearRect());
    add(L"title.minimize", core::tr(L"Minimize"), ui::UiaRole::Button,
        title_bar_.minimize_rect());
    add(L"title.maximize", core::tr(IsZoomed(window_) != FALSE ? L"Restore" : L"Maximize"),
        ui::UiaRole::Button, title_bar_.maximize_rect());
    add(L"title.close", core::tr(L"Close"), ui::UiaRole::Button, title_bar_.close_rect());

    if (menu_open_) {
        for (std::size_t index = 0; index < menu_entries_.size(); ++index) {
            const MenuEntry& entry = menu_entries_[index];
            if (entry.separator || entry.heading) {
                continue;
            }
            const std::wstring key = L"menu." + std::to_wstring(index) + L"." +
                                     std::to_wstring(static_cast<int>(entry.command));
            if (ui::UiaElement* element =
                    add(key, entry.label, ui::UiaRole::MenuItem, MenuRowRect(index))) {
                element->enabled = entry.enabled;
                element->selected = menu_hover_ == static_cast<int>(index);
            }
        }
    }
    if (ui::UiaElement* status = add(L"status", DisplayedStatusText(), ui::UiaRole::Text,
                                     StatusRect())) {
        status->focusable = false;
    }
    return elements;
}

void MainWindow::StartScreenshot() {
    screenshot_pending_ = true;
    ShowWindow(window_, SW_SHOW);
    ClampWindowToWorkArea();
    SetForegroundWindow(window_);
    InvalidateRect(window_, nullptr, FALSE);
    UpdateWindow(window_);
    SetTimer(window_, kScreenshotTimer,
             static_cast<UINT>(std::max(120, options_.screenshot_delay_ms)), nullptr);
}

void MainWindow::FinishScreenshot() {
    if (!screenshot_pending_) {
        return;
    }
    screenshot_pending_ = false;
    if (!options_.screenshot_path.empty()) {
        InvalidateRect(window_, nullptr, FALSE);
        UpdateWindow(window_);
        CaptureWindowToPng(options_.screenshot_path);
    }
    DestroyWindow(window_);
    window_ = nullptr;
}

void MainWindow::CaptureWindowToPng(const std::wstring& path) {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = std::max(1L, client.right - client.left);
    const int height = std::max(1L, client.bottom - client.top);

    HDC window_dc = GetDC(window_);
    if (window_dc == nullptr) {
        return;
    }
    HDC memory_dc = CreateCompatibleDC(window_dc);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(window_dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap == nullptr || bits == nullptr) {
        DeleteDC(memory_dc);
        ReleaseDC(window_, window_dc);
        return;
    }
    HGDIOBJ previous = SelectObject(memory_dc, bitmap);
    // A Direct2D window can return a blank surface through PrintWindow even when
    // it paints normally. Copy the window DC first and keep PrintWindow as the
    // fallback for occlusion or a failed blit.
    if (BitBlt(memory_dc, 0, 0, width, height, window_dc, 0, 0, SRCCOPY) == FALSE) {
        PrintWindow(window_, memory_dc, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
    }
    GdiFlush();

    ComPtr<IWICImagingFactory> factory;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(factory.GetAddressOf()));
    if (factory) {
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (SUCCEEDED(factory->CreateStream(stream.GetAddressOf())) &&
            SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
            SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr,
                                             encoder.GetAddressOf())) &&
            SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
            SUCCEEDED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) &&
            frame && SUCCEEDED(frame->Initialize(nullptr))) {
            frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height));
            WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
            frame->SetPixelFormat(&format);
            frame->WritePixels(static_cast<UINT>(height), static_cast<UINT>(width) * 4,
                               static_cast<UINT>(width) * 4 * static_cast<UINT>(height),
                               static_cast<BYTE*>(bits));
            frame->Commit();
            encoder->Commit();
        }
    }

    SelectObject(memory_dc, previous);
    DeleteObject(bitmap);
    DeleteDC(memory_dc);
    ReleaseDC(window_, window_dc);
}

} // namespace uf::app
