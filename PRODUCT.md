<!-- unforgettable:product-schema 1 -->

# Product

## Platform

windows

## Stack

C++23, Win32, Direct2D, DirectWrite, Windows Imaging Component, CMake 3.25+,
Ninja, MSVC 2022 Build Tools. A native Win32 application; no Electron, Chromium
or JavaScript runtime.

## Users

Windows 10 and Windows 11 users who search local files all day and want the
keyboard to stay in charge: developers jumping to a source file, designers
finding an asset by extension, office workers reopening a document, and anyone
who wants a launcher that is already running when they need it. They value
instant results, a quiet window, low resource use and an explicit answer about
which index produced the list. The first release targets x64 Windows.

## Product Purpose

Unforgettable Search is a native Windows launcher and instant file search
modeled on Everything. `Ctrl+Alt+Space` brings it up; typing filters an in-memory
index of names and paths; `Enter` opens the selected item and the window gets out
of the way. When the process is elevated it reads the NTFS MFT and follows the
USN journal. When it is not, it builds a real folder index of Desktop, Documents,
Downloads, Pictures, Music, Videos and OneDrive. Success means the result appears
in tens of milliseconds, the status bar says which index answered, and the app
never pretends to know something it does not.

## Positioning

The speed and keyboard precision of Everything in a quiet, native Windows shell:
one Manrope-based visual system, no browser runtime, no content indexing, no
cloud, no telemetry. Where Windows Search is a service that indexes content,
Unforgettable Search is a launcher that indexes names and paths and labels the
source. Where a web-based launcher needs a runtime, this needs a hotkey.

## Operating Context

Daily local search on Windows drives: summoning the launcher over the current
app, typing a fragment or an `ext:` filter, moving with the arrow keys, opening a
file or revealing it in Explorer, copying a path, hiding the window and
summoning it again. At rest the list shows recent items and Start Menu apps. The
app lives in the notification area, can start at sign-in, stays single instance
and hides on close. On an elevated launch it indexes NTFS through the MFT and
keeps up through the USN journal; on a normal launch it scans the known user
folders and reuses the folder cache. Files stay local; names and paths are
indexed, contents are not.

## Capabilities and Constraints

First release scope: native borderless window with a custom title bar, search
pill, All/Files/Folders/Apps chips, results list with Recent and Start Menu apps
at rest, 280 DIP detail panel, status bar, settings menu (theme, index mode,
hidden items, always on top, hide when focus is lost, open at sign-in,
English/Spanish, reindex, restart elevated, exit), tray icon, `Ctrl+Alt+Space`
hotkey, single instance, hide on close, optional start at sign-in, English and
Spanish, dark/light/high-contrast themes with high contrast following the system
palette, UI Automation provider, and a command line for screenshots, initial
query, theme, language, background start and development DPI checks.

Indexing: the NTFS MFT plus USN journal when elevated; a real folder index of
Desktop, Documents, Downloads, Pictures, Music, Videos and OneDrive otherwise.
In-memory name/path index, binary cache under
`%LOCALAPPDATA%\UnforgettableSearch\index`, USN catch-up for the MFT path, and
folder cache reuse when present. The status bar labels "MFT index" or "Folder
index" explicitly.

Query language: terms, quoted phrases, `!` or `-` negation, `ext:png,jpg`,
`path:Documents`, `folder:` / `folder:name`, `file:` / `file:name`, `app:`,
`type:folder`, `type:file`, `type:app` (also `is:`), `drive:c:` / `in:` / `vol:`,
`case:on` / `case:off`, and `*` / `?` wildcards. No size or date filters in v1.

Measured on 2026-12-15 in this non-elevated environment: 227,439 indexed items;
`ext:md` returned 4,077 matches in 1.6–8.4 ms across app captures (8.4 ms worst
observed); the developer probe measured `ext:md` at 0.85–2.41 ms, `ext:png` at
1.29–1.33 ms and `path:Downloads ext:md` at 14.34–15.78 ms over two runs; 56/56
core checks pass. These are single-machine numbers, not a general benchmark. The
query target is under 50 ms.

Constraints: no content search, no size or date filters, no network indexing,
no installer, code signing or auto-update in v1. The MFT/USN code is implemented
and unit-tested at the parser and record level, but the elevation path could not
be exercised in the current non-elevated environment. The folder index is a
snapshot; press `Ctrl+R` or `F5`, or choose **Reindex**, to see new files.
License selection is pending.

## Brand Commitments

Product name: Unforgettable Search. Developer: iyesska. Family slogan:
"Everything in its place. Nothing in your way." Official typeface: Manrope
(embedded with its OFL license). Minimalist premium direction; restrained
colour, precise spacing, consistent iconography. The wordmark is
`UNFORGETTABLE`, tracked; the mark is the Unforgettable mark. The interface uses
theme tokens only, real data only, and no decorative visual language.

## Evidence on Hand

The product specification provided by iyesska. Real Windows files and folders.
Screenshots in `docs/screenshots/` captured from the running app: startup in
dark, an `ext:md` query in dark, light and Spanish, and a 150% scale check.
Measured timings from 2026-12-15 and a 56/56 core check run. Manrope font files
under
`assets/fonts/` with the SIL Open Font License. Application icons under
`assets/icons/`. No testimonials, benchmarks or screenshots may be invented.

## Product Principles

1. Trust is the feature: names and paths only, file contents never read, nothing leaves the PC.
2. Speed is felt: the hotkey shows the window and results land before the hand reaches the mouse.
3. Say which index answered: MFT and folder indexes are different, and the status bar never blurs them.
4. Real data only: no placeholder rows, invented counts or controls that do nothing.
5. Native to Windows, not a web page in a frame.
6. Honest engineering: measured claims, explicit limitations, no mockups.

## Accessibility & Inclusion

Keyboard operation is required for every core action: summoning the launcher,
filtering, moving through results, opening, revealing, copying a path, editing
the query, reindexing, toggling hidden items, opening settings and hiding the
window. High-DPI, system theme and Windows high-contrast support are required. A
window-hosted UI Automation provider exposes the search field, filter chips,
result rows, detail actions, title-bar buttons and status line with localized
names, correct control types, bounds and selection/focus state, and implements
Invoke, Toggle, RangeValue, SelectionItem, Scroll and Value patterns. Status
changes are announced through a polite live region.
