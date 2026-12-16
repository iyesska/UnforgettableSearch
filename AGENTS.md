# Project rules

Unforgettable Search is a native C++23 Windows launcher and instant file search:
Win32, Direct2D, DirectWrite, Windows Imaging Component, CMake 3.25+, Ninja and
MSVC 2022 Build Tools. No Electron, Chromium or JavaScript runtime, and no
fabricated data or controls that do nothing.

## UI authority

Before changing any pixel, read `docs/design-system.md`. It is the repository
copy of the `unforgettable-design` skill supplied by iyesska and the authority
for colors, typography, spacing, components, states, motion, localization and
accessibility in this repository. It overrides generic design skills. Do not
create, edit or rely on a `.opencode` copy for UI guidance.

The skill describes the whole Unforgettable family. Where it names a surface
this launcher does not have (sidebar, tabs, Quick Look), apply the same tokens,
type scale, geometry, state rules and restraint to the launcher surfaces that do
exist. Do not import a new motif or a second visual language.

Read the code before drawing:

1. `src/ui/theme/theme.h` and `src/ui/theme/theme.cpp` - the only color tokens.
2. `src/ui/ui_geometry.h` - shared chrome and launcher metrics.
3. `src/ui/rendering/renderer.h` - text, brush, clipping and DPI helpers.
4. `src/ui/rendering/icons.h` - the icon family; add a glyph there, never inline one.
5. The component in `src/ui/components/` closest to what you are building.
6. `PRODUCT.md` - product intent and constraints.

If a value is not in the theme or the geometry header, add it to the right one
instead of hard-coding it in a new file.

## Non-negotiables

- **Real data only.** No placeholder rows, lorem strings, invented counts or
  controls that do nothing. When data is missing, show the real loading, empty
  or error state that the surrounding view already uses.
- **Manrope only.** The embedded font is the single typeface, including the
  wordmark. No Segoe UI, no icon fonts, no emoji, no letter-spaced display faces.
- **Theme tokens only.** A component never writes a literal color. Dark, light
  and high contrast must all come from `Theme`; if you add a semantic token, add
  it to all three branches of `make_theme` and to `Theme`.
- **No new visual language.** No gradients, glass, blur, noise, bevels, colored
  glows or decorative illustration. Depth comes from the surface tones, one
  hairline border and the layered shadow used by floating surfaces.
- **Native behavior behind every pixel.** New clicks, keys and rows need a real
  command, a keyboard path and a UI Automation node.
- **No UI-thread I/O.** Indexing, search, enumeration and shell calls stay on
  their workers; painting reads prepared data only. Do not add filesystem work
  to paint or input paths. The existing detail-panel metadata lookup and
  recent-item existence checks are bounded exceptions; do not expand them into
  directory walks, content reads or thumbnail work.
- **No dead controls.** If an action cannot succeed, disable it or explain the
  real state; do not ship a control that only looks enabled.
- **Measured claims only.** Do not invent benchmarks, testimonials or
  screenshots. If you cite a number, state the machine and environment.
- **Publish on every push.** Every push to GitHub updates `README.md` to match
  the change and publishes a GitHub release for the pushed version, with a
  matching `vX.Y.Z` tag and the portable Windows zip asset. Bump
  `project(... VERSION ...)` in `CMakeLists.txt` and the `US_VERSION` fallback
  in `src/app/main.cpp` when the version changes.

## Architecture

| Area | Path | Responsibility |
| --- | --- | --- |
| Core search | `src/core/search` | `FileIndex`, query parser and matcher, `SearchEngine`, `Indexer`, MFT/USN reader, folder scan, exclusion rules, Start Menu app index, thread pool. |
| Core storage | `src/core/storage` | `settings.ini` load/save and local data paths. |
| Core text | `src/core/text` | `core::tr`, size and date formatting, UTF-8 conversion. |
| Windows platform | `src/platform/windows` | Elevation and relaunch, per-user sign-in entry, shell open/reveal/properties/clipboard, system theme and high contrast, Win32 error text. |
| UI | `src/ui` | Direct2D/DirectWrite renderer, theme, geometry, icons, title bar, UI Automation provider. |
| Application | `src/app` | `wWinMain`, single instance, main window, Options page, result context menu, tray, hotkey, screenshot capture. |

Indexing and search run on background workers. The UI thread reads prepared
results and paints. Do not move indexing, folder enumeration, MFT reads, shell
calls or Start Menu scanning onto the window thread.

## Indexing and search

- Elevated: read the NTFS MFT and follow the USN journal for live updates.
  Non-elevated: build the real folder index of Desktop, Documents, Downloads,
  Pictures, Music, Videos and OneDrive. Do not silently present one as the other.
- The status bar must label the source as `MFT index` or `Folder index`, and a
  folder index must say `Refresh to see new files`.
- Cache under `%LOCALAPPDATA%\UnforgettableSearch\index`. The MFT cache is
  validated before reuse (volume serial, journal id, USN range); the folder cache
  is reused when present and its exclusion signature matches. Keep validation
  honest; a corrupt or stale cache must rebuild, not return wrong results.
- Exclusions live in `src/core/search/exclusions.*`: hidden/system toggles,
  normalized folder paths and single-name wildcard patterns. Apply them when
  pruning the folder scan and when filtering search results (so the MFT path is
  covered too), and include the exclusion signature in folder-cache validation.
  Do not implement exclusions only in the UI layer.
- The MFT path catches up through the USN journal. The folder path is a snapshot;
  `Ctrl+R` and `F5` reindex, the tray menu offers **Reindex**, and changing an
  exclusion refreshes the index.
- Search runs on the worker and the newest generation wins. Do not block the UI
  thread on a query or repaint stale results over newer ones.
- Add query syntax in `src/core/search/query.cpp`, document it in `README.md`,
  and add or update checks in `tests/test_main.cpp`. No size or date filters in
  v0.2 unless the product scope changes first.
- Keep `core::tr` strings exact in English and Spanish. Do not ship a string that
  exists only in a screenshot or a menu.

## UI and accessibility

- The launcher keeps the family chrome: custom borderless title bar, search
  pill, All/Files/Folders/Apps chips, results list, 280 DIP detail panel, status
  bar, Options page and result context menu. Use the shared geometry constants,
  not new numbers.
- File details show Kind, Size, Modified and Location. App details show Kind,
  Shortcut, Target and Modified. Do not add a field that has no real value.
- Every interactive element needs default, hover, pressed, keyboard focus and
  disabled states, plus selected where selection exists. Hover changes a surface
  or text tone, never geometry.
- Publish every new control and row in the UI Automation snapshot with a stable
  key, localized name, correct control type and bounds. Expose selected, focused,
  toggled, value, position and count where they apply. If an element can outlive
  a result set, key it by something that identifies the item, not only by its
  position.
- Keep a keyboard path for every action and announce status changes through the
  existing polite live region. A control with no keyboard or UIA path is not
  finished.
- Verify dark, light and high contrast at 100% and 150% scaling. The renderer
  works in DIPs; do not scale constants again by DPI.

## Build and verify

From the repository root in PowerShell:

```powershell
cmd /c '"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --preset release -S . && cmake --build --preset release'
```

Run the core suite:

```powershell
build\release\bin\us_core_tests.exe
```

Current expected output: `90 checks, 0 failures`. If you add checks, update this
number and the performance/status text in `README.md`.

Launch the application:

```powershell
build\release\bin\UnforgettableSearch.exe
```

Run the developer probe when index size or query latency changes:

```powershell
build\release\bin\us_probe.exe
```

The probe scans the default folder roots and prints query timings without
starting the UI. Treat its numbers as single-machine measurements and label them
with the environment.

## Screenshots

Capture visual checks to `build\` or `%TEMP%`; do not overwrite
`docs\screenshots\` unless the change is meant to update the documentation.

```powershell
build\release\bin\UnforgettableSearch.exe --screenshot build\startup-dark.png --dark --english
build\release\bin\UnforgettableSearch.exe --screenshot build\hero-dark.png --query "ext:md" --dark --english
build\release\bin\UnforgettableSearch.exe --screenshot build\hero-light.png --query "ext:md" --light --english
build\release\bin\UnforgettableSearch.exe --screenshot build\hero-es.png --query "ext:md" --dark --spanish
build\release\bin\UnforgettableSearch.exe --screenshot build\hero-dark-150.png --query "ext:md" --dark --english --scale 1.5
build\release\bin\UnforgettableSearch.exe --screenshot build\options-dark.png --options --dark --english
build\release\bin\UnforgettableSearch.exe --screenshot build\context-menu-dark.png --query "ext:md" --context-menu --dark --english
```

`--screenshot` captures the window and exits. At 150% the host work area may clamp
the window height; note the real pixel size when you record the image.

## Repository hygiene

- Do not commit `.opencode/`, `build/`, `dist/`, `.vs/`, `out/`, caches, logs or
  PDBs. `.gitignore` covers these.
- Do not add third-party code beyond the Windows SDK (Win32, Direct2D,
  DirectWrite, Windows Imaging Component, UI Automation) and the Manrope
  typeface without iyesska's approval.
- No installer, code signing or auto-update in v0.2.0. Do not add them as a side
  effect of another change.
- License selection is pending. Do not relicense the repository.
- Release builds are published as a GitHub release on the pushed version tag
  with a portable zip asset built from the Release output; do not commit the zip
  or build output to the repository.

## Definition of done

Before calling work finished:

1. Build Release with the command above.
2. Run `us_core_tests.exe`; the core suite must pass.
3. For UI work, capture or inspect dark, light and high contrast at 100% and
   150%, and check that every color comes from `Theme`, every size from a named
   constant or `ui_geometry.h`, and every string from `core::tr`.
4. Exercise the change with mouse, keyboard and UI Automation.
5. Update `README.md` for user-visible behavior; update `PRODUCT.md` only if the
   product intent changed.
6. Leave the tree clean, and do not commit `.opencode`.
7. For every push to GitHub, update `README.md` and publish a GitHub release for
   that version with a matching tag and portable zip asset, then verify the
   published release.
