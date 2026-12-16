# Unforgettable Search

**Everything in its place. Nothing in your way.**

A native Windows launcher and instant file search modeled on Everything. Press
`Ctrl+Alt+Space`, type a name, path or extension, and open the result without
leaving the keyboard. The index is local, the window is quiet, and the status bar
says which index answered.

## Status

**v0.2.0 — implemented and built.** Adds an in-window Options page, index
exclusions and a result context menu to the native shell, folder index, binary
cache, search worker, query language, Start Menu app index, launcher UI, tray
icon and global hotkey, settings, English/Spanish localization, UI Automation
provider and core test suite.

The MFT/USN reader is implemented and unit-tested at the parser and record
level. The elevation path could not be exercised in the current non-elevated
environment, so the folder index is the verified path in this release. There is
no installer, code signing or auto-update in v0.2.0.

## Screenshots

| Startup | `ext:md`, dark |
| --- | --- |
| ![Startup in the dark theme: search pill, filter chips, Start Menu apps and the detail panel](docs/screenshots/startup-dark.png) | ![ext:md query in the dark theme: 4,077 matches](docs/screenshots/hero-dark.png) |
| Search pill, All/Files/Folders/Apps chips, Start Menu apps and the 280 DIP detail panel. | 4,077 matches for `ext:md` in the folder index of 227,439 items; 2.9 ms. |

| `ext:md`, light | `ext:md`, Spanish |
| --- | --- |
| ![ext:md query in the light theme](docs/screenshots/hero-light.png) | ![ext:md query in Spanish, dark theme](docs/screenshots/hero-es.png) |
| The same query and result set in the light theme; 2.7 ms. | The same query with the Spanish interface; 3.6 ms. |

| 150% scale check |
| --- |
| ![ext:md query at 150% scale](docs/screenshots/hero-dark-150.png) |
| Captured at 1320 × 720 because the host work area clamps the window height; 2.7 ms. The detail panel drops fields that do not fit at this height. |

| Options, dark | Options, light |
| --- | --- |
| ![Options page in the dark theme: index source, exclusions and excluded patterns](docs/screenshots/options-dark.png) | ![Options page in the light theme](docs/screenshots/options-light.png) |
| Index source and status, exclusions, excluded folder and patterns, inline pattern field and the Results section. | The same Options page in the light theme. |

| Options, Spanish | Options at 150% scale |
| --- | --- |
| ![Options page in Spanish, dark theme](docs/screenshots/options-es.png) | ![Options page at 150% scale](docs/screenshots/options-dark-150.png) |
| The Spanish interface with the same real settings. | Captured at 1320 × 720 because the host work area clamps the window height. |

| Result context menu, dark | Result context menu, Spanish |
| --- | --- |
| ![Result context menu in the dark theme](docs/screenshots/context-menu-dark.png) | ![Result context menu in the Spanish interface](docs/screenshots/context-menu-es.png) |
| Open, reveal, copy, exclude folder or extension, and properties for the selected `SKILL.md` result. | The same context menu in Spanish. |

All images are captures of the running v0.2.0 application in this non-elevated
environment. The Options captures were taken with real exclusions applied on the
test machine (exclude hidden items, `C:\Users\yessk\Downloads`, `*.tmp` and
`node_modules`), which brought the folder index to 59,460 items. In these
captures another running application already owned `Ctrl+Alt+Space`, so the
status bar shows the real **Hotkey unavailable** warning instead of the shortcut
hint.

## Features

### Launcher

- Global `Ctrl+Alt+Space` hotkey. If another application already owns the
  combination, the status bar reports that the hotkey is unavailable.
- Single instance: a second launch asks the running window to show and exits.
- Tray icon: left click shows the window; right click offers **Show window**,
  **Reindex** and **Exit**.
- Hide on close: the title-bar close button hides to the notification area.
  **Exit** in the tray menu quits the process.
- Optional **Open at sign-in** through a per-user Run entry, with no
  administrator rights required.
- In-window **Options page** (`Ctrl+,` or the gear button): Index (source mode,
  current status, reindex, restart elevated), Exclusions, Results, Appearance
  (theme, language) and Window (always on top, hide when focus is lost, open at
  sign-in). The page scrolls and supports mouse, keyboard and UI Automation;
  Back returns to search.

### Indexing

- Elevated: reads the NTFS MFT and follows the USN journal for live updates.
- Not elevated: builds a real folder index of Desktop, Documents, Downloads,
  Pictures, Music, Videos and OneDrive.
- In-memory name/path index with a binary cache under
  `%LOCALAPPDATA%\UnforgettableSearch\index`. The MFT path catches up through the
  USN journal; the folder cache is reused when present and its exclusion
  signature matches.
- Exclusions: hidden items, system items, excluded folders and single-name
  wildcard patterns such as `*.tmp` or `node_modules`. Excluded folders and
  names are pruned during folder scans and filtered out of every search result
  on both the folder and MFT paths. Changing an exclusion saves `settings.ini`,
  invalidates the folder cache through its exclusion signature and refreshes
  the index.
- The status bar labels the source as **MFT index** or **Folder index**. A
  folder index also says **Refresh to see new files**.
- Start Menu applications come from the common and per-user Programs folders,
  with shortcuts resolved to their targets.

### Search

- Everything-style query language: terms, quoted phrases, negation, extension,
  path, type, drive, case and wildcard filters. See [Search syntax](#search-syntax).
- Queries run on a worker thread; the UI thread paints prepared results only.
- Exclusions from the Options page are applied on top of the query, so excluded
  items never appear in results.
- Relevance ordering, a hidden-items toggle, match count and elapsed time in the
  status bar.
- Query target: under 50 ms. Measured results are in [Performance](#performance).

### Interface

- Custom borderless title bar with the `UNFORGETTABLE` wordmark, minimize,
  maximize/restore and close.
- Search pill, All/Files/Folders/Apps chips, results list with **Recent** and
  **Start Menu apps** at rest, 280 DIP detail panel and status bar.
- File details: Kind, Size, Modified, Location. App details: Kind, Shortcut,
  Target, Modified.
- In-window Options page: index source and status, reindex, restart elevated;
  exclude hidden or system items; add folders with the native folder picker or
  remove them; add inline wildcard patterns or remove them; show hidden items;
  theme; language; always on top; hide when focus is lost; open at sign-in.
- Result context menu on right click or `Shift+F10` / the Apps key: Open file,
  Open folder or Run app; Reveal in Explorer; Copy path; Copy name; Exclude
  parent folder or Exclude this folder; Exclude `*.ext` files; Properties.
  Entries that do not apply are disabled. Exclusion commands update settings
  and refresh the index.
- Real data only. Manrope only. Theme tokens only. Dark, light and
  high-contrast themes; high contrast follows the system palette.
- English and Spanish, following the system UI language or the Options page.
- File actions: open, reveal in Explorer, properties, copy path and copy name.

### Automation and tests

- A window-hosted UI Automation provider exposes the search field, filter chips,
  result rows, detail actions, title-bar buttons, status line, Options page rows
  (toggles, actions, pattern field, remove buttons and Back) and result context
  menu entries (as `MenuItem` controls) with localized names, control types,
  bounds and selection/focus state. Status changes are announced through a
  polite live region.
- The core suite covers the query parser, matching, index search, exclusion
  normalization/matching/signature, folder-scan filtering, cache round-trip,
  USN record parser, settings round-trip, formatting and localization: 90/90
  checks pass.
- `us_probe.exe` is a developer probe that scans the default folder roots and
  prints query timings without starting the UI.

## Requirements

Unforgettable Search is written in C++23 with Win32, Direct2D, DirectWrite and
Windows Imaging Component. There is no Electron, Chromium or JavaScript runtime.

- Windows 10 or Windows 11 (x64).
- Visual Studio 2022 Build Tools with the MSVC C++ workload and a Windows SDK.
- CMake 3.25 or newer and Ninja on `PATH`.
- PowerShell 5.1 or newer.

## Build

From the repository root in PowerShell:

```powershell
cmd /c '"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --preset release -S . && cmake --build --preset release'
```

The `cmd /c` wrapper loads the MSVC environment before CMake configures and
builds the `release` preset. Adjust the `vcvars64.bat` path if Build Tools is
installed somewhere else.

Run the core suite:

```powershell
build\release\bin\us_core_tests.exe
```

Expected output: `90 checks, 0 failures`.

Launch the application:

```powershell
build\release\bin\UnforgettableSearch.exe
```

Run the developer probe:

```powershell
build\release\bin\us_probe.exe
```

The probe scans the default folder roots, prints the index size, then runs a
fixed set of queries and prints matches and elapsed milliseconds.

## Run and command line

```text
UnforgettableSearch.exe [options]
```

| Option | Effect |
| --- | --- |
| `--screenshot <path>` | Save a window screenshot and exit. Parent folders are created if needed. |
| `--screenshot-delay <ms>` | Wait before taking the screenshot. Default 700 ms; clamped to at least 120 ms. |
| `--query <text>` | Start with a query in the search field. |
| `--options` | Open the Options page on launch. |
| `--context-menu` | Open the selected result's context menu on launch, for screenshot and development checks. |
| `--dark` | Use the dark theme for this launch. |
| `--light` | Use the light theme for this launch. |
| `--english` | Use English for this launch. |
| `--spanish` | Use Spanish for this launch. |
| `--background` | Start minimized to the notification area. |
| `--scale <factor>` | Development DPI override, 0.75 to 3.0. |
| `--help` | Show the usage message. |
| `--version` | Show the version. |

Example screenshot runs:

```powershell
build\release\bin\UnforgettableSearch.exe --screenshot build\check.png --query "ext:md" --dark --english
build\release\bin\UnforgettableSearch.exe --screenshot build\options.png --options --dark --english
build\release\bin\UnforgettableSearch.exe --screenshot build\menu.png --query "ext:md" --context-menu --dark --english
```

`--screenshot` captures the window and exits; it is not an interactive mode.
If another instance is already running, a screenshot request exits with code 3
and leaves that instance in charge of the window.
`-h` and `/?` are accepted aliases for `--help`, and `-v` for `--version`.

## Search syntax

Terms are case-insensitive by default. Multiple positive terms must all match.
Negation uses `!` or `-` and applies to name terms and extension/path filters.

| Syntax | Meaning |
| --- | --- |
| `report` | Name contains `report`. |
| `"annual report"` | Quoted phrase; spaces are part of the term. |
| `!draft` or `-draft` | Exclude names containing `draft`. |
| `ext:png,jpg` | Extension filter. Comma or semicolon separates values; a leading dot is accepted. |
| `path:Documents` | Path segment filter. Several values and path separators are accepted. |
| `folder:` | Folders only. |
| `folder:name` | Folders whose name contains `name`. |
| `file:` | Files only. |
| `file:name` | Files whose name contains `name`. |
| `app:` | Apps only. |
| `app:name` | App name term; restricts the result to apps. |
| `type:folder`, `type:file`, `type:app` | Result type. `is:` is an alias. |
| `drive:c:` | Volume filter. `in:` and `vol:` are aliases. |
| `case:on` or `case:off` | Match-case control; can appear anywhere in the query. |
| `*` and `?` | Wildcards on a name term: any run of characters and one character. |

Examples:

```text
ext:md
path:Downloads ext:md
folder:Projects
file:notes !draft
app:terminal
drive:c: ext:png
"quarterly report" ext:pdf
case:on README
```

Items removed by Options exclusions never appear in results. There are no size
or date filters in v0.2.0, and file contents are not searched.

## Keyboard

| Shortcut | Action |
| --- | --- |
| `Ctrl+Alt+Space` | Show or hide the launcher. |
| `Ctrl+1` … `Ctrl+4` | All, Files, Folders, Apps. |
| `Tab` / `Shift+Tab` | Cycle filters. |
| `Up` / `Down` | Move the selection. |
| `PageUp` / `PageDown` | Move one page. |
| `Home` / `End` | First or last result when the result list has focus; in the search field they move the caret. |
| `Enter` | Open the selected item. |
| `Ctrl+Enter` | Reveal the selected item in Explorer. |
| `Ctrl+Shift+C` | Copy the selected item's path. |
| `Shift+F10` or the Apps key | Open the selected result's context menu. |
| `Esc` | Clear the search-field selection, then the query, then hide the window. |
| `Ctrl+A`, `Ctrl+C`, `Ctrl+X`, `Ctrl+V` | Select all, copy, cut and paste in the search field. |
| `Ctrl+R` or `F5` | Reindex. |
| `Ctrl+Shift+H` | Toggle hidden items. |
| `Ctrl+,` | Open the Options page. |

In the Options page:

- `Up` / `Down`, `Tab` / `Shift+Tab`, `PageUp` / `PageDown` and `Home` / `End`
  move through the rows; `Enter` or `Space` activates the selected row or
  toggles a switch.
- `Delete` removes the selected excluded folder or pattern.
- `F5` or `Ctrl+R` reindexes.
- `Esc` closes Options and returns to search; **Back** in the header does the
  same. While editing a pattern, `Enter` adds it and `Esc` cancels the edit
  without closing the page. Typing, `Backspace`, `Delete`, `Left`/`Right`,
  `Home`/`End` and `Ctrl+V` edit the pattern field.

With the result context menu open:

- `Up` / `Down` move between enabled entries; `Enter` runs the selected entry.
- `Esc` or a click outside closes the menu.

## Architecture

| Area | Path | Responsibility |
| --- | --- | --- |
| Core search | `src/core/search` | `FileIndex` (name/path storage), query parser and matcher, `SearchEngine`, `Indexer`, MFT/USN reader, folder scan, exclusion rules (`exclusions.*`), Start Menu app index, thread pool. |
| Core storage | `src/core/storage` | Settings load/save and the local data paths. |
| Core text | `src/core/text` | `core::tr` localization, size and date formatting, UTF-8 conversion. |
| Windows platform | `src/platform/windows` | Elevation and relaunch, per-user sign-in entry, shell open/reveal/properties/clipboard, system theme and high contrast, Win32 error text. |
| UI | `src/ui` | Direct2D/DirectWrite renderer, theme tokens, shared geometry, icons, title bar, UI Automation provider. |
| Application | `src/app` | `wWinMain`, single-instance handling, main window, Options page, result context menu, tray, hotkey, screenshot capture. |

Indexing and search run on background workers. The UI thread paints prepared
results. Exclusions are evaluated in the folder scan and in the search engine,
not only in the window. Changing exclusions rewrites the folder cache signature
and refreshes the index. The detail panel reads basic file metadata (size and
timestamps) when the selection changes. `tests/` contains the core suite and
`tools/probe.cpp` is the developer probe.

## Privacy

- The index stores names, paths and basic file attributes. Search never reads
  file contents. The detail panel reads size and timestamps on demand, and the
  app index resolves Start Menu shortcuts to their targets.
- The index cache, exclusion signature and `settings.ini` stay under
  `%LOCALAPPDATA%\UnforgettableSearch`. Exclusion folders and patterns are saved
  in `settings.ini`.
- No telemetry, no network calls, no accounts. Nothing leaves the PC.
- Elevation is opt-in. The executable starts as `asInvoker`; **Restart elevated**
  asks for administrator rights through UAC so the MFT path can run.

## Performance

Measured on 2026-12-16 in this non-elevated environment, using the folder index:

| Measurement | Result |
| --- | --- |
| Indexed items in the app's folder cache | 227,439 |
| `ext:md` matches in the app | 4,077 |
| `ext:md` in the app | 2.7–3.6 ms across the captures above (3.6 ms worst observed) |
| Entries from a fresh `us_probe` scan | 219,843–219,848 |
| `ext:md` via `us_probe` | 4,077 matches in 1.52–1.79 ms |
| `ext:png` via `us_probe` | 2,594–2,599 matches in 1.34–1.36 ms |
| `path:Downloads ext:md` via `us_probe` | 2,571 matches in 13.34–13.67 ms |
| Core checks | 90/90 pass |

The probe ranges cover two runs, because query latency moves between runs. The
Options captures applied exclusions (hidden items, one folder and two patterns)
and reduced the folder index to 59,460 items in that capture. The app cache and
the fresh probe scan differ slightly because the cache was built before some
files changed. The target is under 50 ms per query. These are single-machine
numbers, not a general benchmark; index size, storage and the elevation path
change the result. No MFT timing is claimed here because the elevated path
could not be exercised in this environment.

## Accessibility

- Every core action has a keyboard path: summoning, filtering, navigating,
  opening, revealing, copying path and name, editing the query, opening and
  navigating the Options page, changing exclusions and patterns, opening and
  running context menu entries, reindexing, toggling hidden items, opening
  settings and hiding the window.
- The UI Automation provider exposes the search field, filter chips, result
  rows, detail actions, title-bar buttons, status line, Options page rows and
  context menu entries with localized names, control types, bounds and
  selection/focus state. It implements Invoke, Toggle, RangeValue,
  SelectionItem, Scroll and Value patterns, and publishes status changes
  through a polite live region.
- Options toggles expose TogglePattern; the pattern field exposes ValuePattern
  and SetValue; context menu entries publish as `MenuItem` controls and support
  Invoke.
- Keyboard focus is visible and uses the accent token.
- Dark, light and high-contrast themes come from the theme system; high contrast
  uses the system palette through `GetSysColor`.
- The window is per-monitor DPI aware (V2). `--scale` exists for development
  checks at 100%, 150% and other factors.
- The interface is available in English and Spanish.

## Limitations

- **MFT elevation path not exercised.** The MFT/USN code is implemented and
  unit-tested at the parser and record level, but this non-elevated environment
  could not run the elevated path. The folder index is the verified path in
  v0.2.0.
- **Folder index is a snapshot.** Without elevation there is no USN journal
  following; press `Ctrl+R` or `F5`, or choose **Reindex**, to see new files. The
  status bar says so. Changing an exclusion also refreshes the index.
- **Exclusion limits.** Up to 32 excluded folders and 32 excluded patterns are
  stored; the Options page reports the limit instead of silently dropping an
  entry.
- **No size or date filters, and no content search.** The index is names and
  paths, not file contents.
- **No installer, code signing or auto-update in v0.2.0.** Run the executable
  from the build output.
- **No committed UI test harness in v0.2.0.** The 90 committed checks cover the
  core; Options page and context menu behavior were exercised against the
  running app with mouse, keyboard and UI Automation during verification.
- **License selection is pending.** See [LICENSE](LICENSE).

## Documentation

- [Product brief](PRODUCT.md) — platform, users, purpose, constraints and brand commitments.
- [Agent rules](AGENTS.md) — engineering and UI rules for this repository.
- [Design system](docs/design-system.md) — the repository copy of the unforgettable-design skill, authoritative for UI work.
- [License](LICENSE) — current source-use terms and the Manrope OFL note.

## Third-party

Unforgettable Search uses the Windows SDK: Win32, Direct2D, DirectWrite, Windows
Imaging Component and UI Automation. The only bundled third-party asset is the
Manrope typeface, Copyright 2018 The Manrope Project Authors, licensed under the
SIL Open Font License 1.1. See `assets/fonts/OFL.txt`.

There is no Electron, Chromium or JavaScript runtime, and no other third-party
code in the application.

## License

License selection is intentionally pending. Until a license is added, the source
is provided for evaluation and development with iyesska's permission only. See
[LICENSE](LICENSE).
