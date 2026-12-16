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
which index produced the list. The release targets x64 Windows.

## Product Purpose

Unforgettable Search is a native Windows launcher and instant file search
modeled on Everything. `Ctrl+Alt+Space` brings it up; typing filters an in-memory
index of names and paths; `Enter` opens the selected item and the window gets out
of the way. Exclusions keep folders, patterns, hidden items and system items out
of the index and out of results, and the result context menu puts reveal, copy,
properties and exclusion one action away. When the process is elevated it reads
the NTFS MFT and follows the USN journal. When it is not, it builds a real
folder index of Desktop, Documents, Downloads, Pictures, Music, Videos and
OneDrive. Success means the result appears in tens of milliseconds, the status
bar says which index answered, and the app never pretends to know something it
does not.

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
summoning it again. When the list needs tuning, the Options page manages
exclusions and index settings; right-clicking a result can exclude its folder
or extension immediately. At rest the list shows recent items and Start Menu
apps. The app lives in the notification area, can start at sign-in, stays single
instance and hides on close. On an elevated launch it indexes NTFS through the
MFT and keeps up through the USN journal; on a normal launch it scans the known
user folders and reuses the folder cache. Files stay local; names and paths are
indexed, contents are not.

## Capabilities and Constraints

Release scope (v0.2.0): native borderless window with a custom title bar, search
pill, All/Files/Folders/Apps chips, results list with Recent and Start Menu apps
at rest, 280 DIP detail panel, status bar, in-window Options page (Index source
and status, reindex, restart elevated; Exclusions with hidden/system toggles, a
folder list with native folder picker, and an inline wildcard pattern editor;
Results show-hidden toggle; Appearance theme and language; Window always on top,
hide when focus is lost and open at sign-in), result context menu (Open file /
Open folder / Run app, Reveal in Explorer, Copy path, Copy name, Exclude parent
folder or this folder, Exclude extension files, Properties), tray icon,
`Ctrl+Alt+Space` hotkey, single instance, hide on close, optional start at
sign-in, English and Spanish, dark/light/high-contrast themes with high contrast
following the system palette, UI Automation provider, and a command line for
screenshots, initial query, Options page, context menu, theme, language,
background start and development DPI checks.

Indexing: the NTFS MFT plus USN journal when elevated; a real folder index of
Desktop, Documents, Downloads, Pictures, Music, Videos and OneDrive otherwise.
In-memory name/path index, binary cache under
`%LOCALAPPDATA%\UnforgettableSearch\index`, USN catch-up for the MFT path, and
folder cache reuse when present and when the exclusion signature matches.
Exclusions normalize folder paths and single-name wildcard patterns, prune the
folder scan and filter every search result on both paths; changing an exclusion
saves settings, invalidates the folder cache signature and refreshes the index.
The status bar labels "MFT index" or "Folder index" explicitly.

Query language: terms, quoted phrases, `!` or `-` negation, `ext:png,jpg`,
`path:Documents`, `folder:` / `folder:name`, `file:` / `file:name`, `app:`,
`type:folder`, `type:file`, `type:app` (also `is:`), `drive:c:` / `in:` / `vol:`,
`case:on` / `case:off`, and `*` / `?` wildcards. Excluded items never appear in
results. No size or date filters in v0.2.0.

Measured on 2026-12-16 in this non-elevated environment: 227,439 indexed items;
`ext:md` returned 4,077 matches in 2.7–3.6 ms across app captures (3.6 ms worst
observed); the developer probe measured `ext:md` at 1.52–1.79 ms, `ext:png` at
1.34–1.36 ms and `path:Downloads ext:md` at 13.34–13.67 ms over two runs; 90/90
core checks pass. An Options capture with exclusions applied on the test machine
(hidden items, one folder and two patterns) reduced the folder index to 59,460
items. These are single-machine numbers, not a general benchmark. The query
target is under 50 ms.

Constraints: no content search, no size or date filters, no network indexing,
no installer, code signing or auto-update in v0.2.0. The MFT/USN code is
implemented and unit-tested at the parser and record level, but the elevation
path could not be exercised in the current non-elevated environment. The folder
index is a snapshot; press `Ctrl+R` or `F5`, or choose **Reindex**, to see new
files, and changing an exclusion refreshes it. Up to 32 excluded folders and 32
excluded patterns are stored. License selection is pending.

## Brand Commitments

Product name: Unforgettable Search. Developer: iyesska. Family slogan:
"Everything in its place. Nothing in your way." Official typeface: Manrope
(embedded with its OFL license). Minimalist premium direction; restrained
colour, precise spacing, consistent iconography. The wordmark is
`UNFORGETTABLE`, tracked; the mark is the Unforgettable mark. The interface uses
theme tokens only, real data only, and no decorative visual language.

## Evidence on Hand

The product specification provided by iyesska. Real Windows files and folders.
Screenshots in `docs/screenshots/` captured from the running v0.2.0 app:
startup in dark, an `ext:md` query in dark, light and Spanish, a 150% scale
check, the Options page in dark, light, Spanish and at 150%, and the result
context menu in dark and Spanish. Measured timings from 2026-12-16 and a 90/90
core check run. Manrope font files under `assets/fonts/` with the SIL Open Font
License. Application icons under `assets/icons/`. No testimonials, benchmarks
or screenshots may be invented.

## Product Principles

1. Trust is the feature: names and paths only, file contents never read, nothing leaves the PC.
2. Speed is felt: the hotkey shows the window and results land before the hand reaches the mouse.
3. Say which index answered: MFT and folder indexes are different, and the status bar never blurs them.
4. Real data only: no placeholder rows, invented counts or controls that do nothing.
5. Native to Windows, not a web page in a frame.
6. Honest engineering: measured claims, explicit limitations, no mockups.
7. Exclusions are rules, not cosmetics: hiding noise applies to indexing and search, and the index refreshes honestly.

## Accessibility & Inclusion

Keyboard operation is required for every core action: summoning the launcher,
filtering, moving through results, opening, revealing, copying a path or name,
editing the query, opening and navigating the Options page, toggling options,
adding and removing exclusions, opening and running result context menu entries,
reindexing, toggling hidden items, opening settings and hiding the window.
High-DPI, system theme and Windows high-contrast support are required. A
window-hosted UI Automation provider exposes the search field, filter chips,
result rows, detail actions, title-bar buttons, status line, Options page rows
(toggles, actions, pattern field, remove buttons and Back) and context menu
entries as MenuItem controls with localized names, correct control types, bounds
and selection/focus state. It implements Invoke, Toggle, RangeValue,
SelectionItem, Scroll and Value patterns. Status changes are announced through
a polite live region.
