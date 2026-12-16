cmake_minimum_required(VERSION 3.25)

project(UnforgettableSearch
    VERSION 0.2.0
    DESCRIPTION "Native Windows launcher and instant file search"
    HOMEPAGE_URL "https://github.com/iyesska/UnforgettableSearch"
    LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "UnforgettableSearch targets Windows only.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

enable_testing()

set(US_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${US_GENERATED_DIR}")

set(US_RESOURCE_FILE "${US_GENERATED_DIR}/resources.rc")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/app/resources.rc.in" "${US_RESOURCE_FILE}" @ONLY)

# ---------------------------------------------------------------------------
# Core: index, search, storage, localization and Win32 platform helpers.
# ---------------------------------------------------------------------------

set(US_CORE_SOURCES
    src/core/search/app_index.cpp
    src/core/search/exclusions.cpp
    src/core/search/folder_index.cpp
    src/core/search/index.cpp
    src/core/search/indexer.cpp
    src/core/search/mft.cpp
    src/core/search/query.cpp
    src/core/search/search_engine.cpp
    src/core/search/thread_pool.cpp

    src/core/storage/settings.cpp

    src/core/text/format.cpp
    src/core/text/localization.cpp
    src/core/text/utf8.cpp

    src/platform/windows/app_runtime.cpp
    src/platform/windows/shell_integration.cpp
    src/platform/windows/system_theme.cpp
    src/platform/windows/win32_error.cpp
)

add_library(us_core STATIC ${US_CORE_SOURCES})
target_include_directories(us_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(us_core PUBLIC
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)
target_compile_options(us_core PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus /Zc:preprocessor /MP>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra>
)
target_link_libraries(us_core PUBLIC
    advapi32
    ole32
    shell32
    shlwapi
    user32
)

# ---------------------------------------------------------------------------
# Application: Win32 + Direct2D launcher.
# ---------------------------------------------------------------------------

set(US_APP_SOURCES
    src/app/main.cpp
    src/app/main_window.cpp

    src/ui/accessibility/uia_provider.cpp
    src/ui/components/title_bar.cpp
    src/ui/rendering/icons.cpp
    src/ui/rendering/renderer.cpp
    src/ui/theme/theme.cpp

    "${US_RESOURCE_FILE}"
)

add_executable(UnforgettableSearch WIN32 ${US_APP_SOURCES})
target_include_directories(UnforgettableSearch PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${US_GENERATED_DIR}"
)
target_compile_definitions(UnforgettableSearch PRIVATE
    US_VERSION=L\"${PROJECT_VERSION}\"
)
target_compile_options(UnforgettableSearch PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus /Zc:preprocessor /MP>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra>
)
target_link_libraries(UnforgettableSearch PRIVATE
    us_core
    d2d1
    dwrite
    dwmapi
    comctl32
    comdlg32
    ole32
    propsys
    shell32
    shlwapi
    user32
    gdi32
    advapi32
    windowscodecs
    uxtheme
    shcore
    uiautomationcore
)

if(MSVC)
    target_link_options(UnforgettableSearch PRIVATE /MANIFEST:NO)
    set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT UnforgettableSearch)
endif()

# ---------------------------------------------------------------------------
# Developer probe: console diagnostics for folder indexing and query latency.
# ---------------------------------------------------------------------------

add_executable(us_probe tools/probe.cpp)
target_include_directories(us_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(us_probe PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus /Zc:preprocessor /MP>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra>
)
target_link_libraries(us_probe PRIVATE us_core)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------

add_subdirectory(tests)
