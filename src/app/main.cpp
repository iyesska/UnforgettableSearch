#include "app/main_window.h"

#include "core/text/localization.h"

#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>

#ifndef US_VERSION
#define US_VERSION L"0.2.0"
#endif

namespace {

constexpr wchar_t kAppUserModelId[] = L"iyesska.UnforgettableSearch";
constexpr wchar_t kWindowClass[] = L"UnforgettableSearch.Launcher";
constexpr wchar_t kSingleInstanceMutex[] = L"Local\\UnforgettableSearch.SingleInstance";
constexpr UINT kShowMessage = WM_APP + 2;

void show_message(const std::wstring& title, const std::wstring& text, UINT flags) {
    MessageBoxW(nullptr, text.c_str(), title.c_str(), flags);
}

std::wstring usage_text() {
    return L"UnforgettableSearch " US_VERSION L"\n\n"
           L"Usage: UnforgettableSearch.exe [options]\n\n"
           L"  --screenshot <path>       Save a window screenshot and exit\n"
           L"  --screenshot-delay <ms>   Wait before taking the screenshot (default 700)\n"
           L"  --query <text>            Start with a query in the search field\n"
           L"  --options                 Open the Options page on launch\n"
           L"  --context-menu            Open the result context menu (dev/screenshot)\n"
           L"  --dark                    Use the dark theme for this launch\n"
           L"  --light                   Use the light theme for this launch\n"
           L"  --english                 Use English for this launch\n"
           L"  --spanish                 Use Spanish for this launch\n"
           L"  --background              Start minimized to the notification area\n"
           L"  --scale <factor>          Dev override for DPI checks (for example 1.5)\n"
           L"  --help                    Show this message\n"
           L"  --version                 Show the version\n";
}

bool starts_with(std::wstring_view value, std::wstring_view prefix) {
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);

    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    uf::app::StartupOptions options;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool show_usage = false;
    bool show_version = false;
    bool takeover = false;
    std::wstring parse_error;

    for (int index = 1; argv != nullptr && index < argc; ++index) {
        const std::wstring_view argument(argv[index]);
        if (argument == L"--help" || argument == L"-h" || argument == L"/?") {
            show_usage = true;
        } else if (argument == L"--version" || argument == L"-v") {
            show_version = true;
        } else if (argument == L"--takeover") {
            takeover = true;
        } else if (argument == L"--dark") {
            options.force_dark = true;
        } else if (argument == L"--light") {
            options.force_light = true;
        } else if (argument == L"--english") {
            options.force_english = true;
        } else if (argument == L"--spanish") {
            options.force_spanish = true;
        } else if (argument == L"--background") {
            options.background = true;
        } else if (argument == L"--options") {
            options.open_options = true;
        } else if (argument == L"--context-menu") {
            options.open_context_menu = true;
        } else if (argument == L"--screenshot") {
            if (index + 1 >= argc) {
                parse_error = L"--screenshot needs a file path.";
            } else {
                options.screenshot_path = argv[++index];
            }
        } else if (argument == L"--screenshot-delay") {
            if (index + 1 >= argc) {
                parse_error = L"--screenshot-delay needs a number of milliseconds.";
            } else {
                options.screenshot_delay_ms = _wtoi(argv[++index]);
                options.screenshot_delay_ms = std::max(120, options.screenshot_delay_ms);
            }
        } else if (argument == L"--query") {
            if (index + 1 >= argc) {
                parse_error = L"--query needs a search string.";
            } else {
                options.initial_query = argv[++index];
            }
        } else if (argument == L"--scale") {
            if (index + 1 >= argc) {
                parse_error = L"--scale needs a factor such as 1.5.";
            } else {
                const wchar_t* value = argv[++index];
                wchar_t* end = nullptr;
                options.scale_override = static_cast<float>(std::wcstod(value, &end));
                if (end == value || (end != nullptr && *end != L'\0') ||
                    options.scale_override < 0.75f || options.scale_override > 3.0f) {
                    parse_error = L"--scale expects a factor between 0.75 and 3.0.";
                }
            }
        } else if (!argument.empty() && argument.front() == L'-') {
            parse_error = L"Unknown option: " + std::wstring(argument);
        }
    }

    if (argv != nullptr) {
        LocalFree(argv);
    }

    HANDLE mutex = nullptr;
    bool already_running = false;
    if (parse_error.empty() && !show_usage && !show_version) {
        const ULONGLONG deadline = GetTickCount64() + 15000;
        for (;;) {
            mutex = CreateMutexW(nullptr, FALSE, kSingleInstanceMutex);
            if (mutex == nullptr || GetLastError() != ERROR_ALREADY_EXISTS) {
                break;
            }
            CloseHandle(mutex);
            mutex = nullptr;
            if (!takeover || GetTickCount64() >= deadline) {
                already_running = true;
                break;
            }
            Sleep(50);
        }
    }

    int exit_code = 0;
    if (already_running) {
        if (!options.screenshot_path.empty()) {
            OutputDebugStringW(
                L"Unforgettable Search is already running; the screenshot was not captured.\n");
            exit_code = 3;
        } else if (HWND existing = FindWindowW(kWindowClass, nullptr)) {
            PostMessageW(existing, kShowMessage, 0, 0);
        }
    } else if (!parse_error.empty()) {
        show_message(L"Unforgettable Search", parse_error + L"\n\n" + usage_text(),
                     MB_OK | MB_ICONWARNING);
        exit_code = 2;
    } else if (show_usage) {
        show_message(L"Unforgettable Search", usage_text(), MB_OK | MB_ICONINFORMATION);
    } else if (show_version) {
        show_message(L"Unforgettable Search", L"Unforgettable Search " US_VERSION,
                     MB_OK | MB_ICONINFORMATION);
    } else {
        if (!options.screenshot_path.empty()) {
            std::error_code error;
            const std::filesystem::path path(options.screenshot_path);
            if (path.has_parent_path()) {
                std::filesystem::create_directories(path.parent_path(), error);
            }
        }
        uf::app::MainWindow window;
        std::wstring error;
        if (!window.Create(instance, std::move(options), show_command, error)) {
            show_message(uf::core::tr(L"Unforgettable Search could not start."), error,
                         MB_OK | MB_ICONERROR);
            exit_code = 1;
        } else {
            exit_code = window.Run();
        }
    }

    if (SUCCEEDED(com_result)) {
        CoUninitialize();
    }
    if (mutex != nullptr) {
        CloseHandle(mutex);
    }
    return exit_code;
}
