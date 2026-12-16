This is the repository copy of the unforgettable-design skill (supplied by iyesska). It is the authority for UI work in this repository.

The skill text below is copied verbatim.

---
name: unforgettable-design
description: Use for every UI change in Unforgettable, the native Win32/C++23/Direct2D file manager - new components, layouts, colors, type, icons, menus, empty states, motion or accessibility. This project skill overrides generic design skills and encodes the one Manrope-based visual system, the theme tokens in src/ui/theme, the shared geometry constants and the verification loop that keep every screen on-brand.
---

# Unforgettable design

Unforgettable is a premium, quiet, native Windows file manager. The interface is
drawn by our own Direct2D renderer, not by Win32 common controls and not by a web
view. A new surface must look like it was always part of the product: same
surfaces, same type, same restraint.

## Precedence

For UI work in this repository this skill wins over `design-taste-frontend`,
`ui-ux-pro-max`, `frontend-design`, `impeccable`, `design`, `brand` and any other
generic design guidance. Use those only for thinking that this document does not
already decide, and never import a motif that conflicts with the rules below.

## Read before drawing

1. `src/ui/theme/theme.h` and `src/ui/theme/theme.cpp` - the only color tokens.
2. `src/ui/ui_geometry.h` - shared chrome metrics.
3. `src/ui/rendering/renderer.h` - text, brush, clipping and DPI helpers.
4. `src/ui/rendering/icons.h` - the icon family; add a glyph there, never inline one.
5. The component in `src/ui/components/` closest to what you are building.
6. `PRODUCT.md` - product intent and constraints.

If a value is not in the theme or the geometry header, add it to the right one
instead of hard-coding it in a new file.

## Non-negotiables

- **Real data only.** No placeholder rows, lorem strings, invented counts or
  controls that do nothing. When data is missing, show the real loading, empty or
  error state that the surrounding view already uses.
- **Manrope only.** The embedded font is the single typeface, including the
  wordmark. No Segoe UI, no icon fonts, no emoji, no letter-spaced display faces.
- **Theme tokens only.** A component never writes a literal color. Dark, light
  and high-contrast must all come from `Theme`; if you add a semantic token, add
  it to all three branches of `make_theme` and to `Theme`.
- **No new visual language.** No gradients, glass, blur, noise, bevels, colored
  glows or decorative illustration. Depth comes from the four surface tones, one
  hairline border and the layered shadow used by menus and Quick Look.
- **Native behavior behind every pixel.** New clicks, keys and rows need a real
  command, a keyboard path and a UI Automation node.
- **No UI-thread I/O.** Enumeration, search, thumbnails, archive work and shell
  calls stay on their existing workers; painting reads prepared data only.

## Color

Semantic tokens, in order of depth: `window` < `chrome` < `content` < `raised`.
`hover` and `active` are interaction layers, never page backgrounds. `border` is
a 1 px hairline; `border_strong` only outlines floating surfaces (menus, tooltips,
path suggestions, Quick Look).

Text hierarchy is exactly three tones: `text` for primary content, `text_secondary`
for labels and inactive items, `text_muted` for metadata, section labels and hints.
Do not introduce a fourth gray.

Accent is rare and deliberate: focus rings, the active toolbar pill, the 32 x 2
active-pane underline, small icon accents, drop targets and primary actions.
Selection uses `selection`/`selection_text`, not accent. Destructive actions use
`danger`/`danger_hover` with `on_danger` glyphs.

Anchors (verify in `theme.cpp`, do not copy from here): dark window `#08090B`,
content `#101115`, text `#EDEDF1`, accent `#928CFF`; light content `#FFFFFF`,
accent `#5B55D6`. High contrast defers to `GetSysColor` and must stay functional
without accent or shadow.

Transparency is allowed only through `with_alpha` on a token, as menus and
tooltips do for shadow rings. Never alpha-blend text.

## Typography

Manrope, four working weights: Regular (metadata), Medium (body and labels),
Semi Bold (titles, section labels, folders), Extra Bold (fallback mark only).

| Role | Size | Weight | Notes |
| --- | --- | --- | --- |
| Section label, menu heading, wordmark | 9.0-9.5 | Semi Bold | uppercase, tracked 1.25-1.6 |
| Menu footer, drive detail, shortcut hint | 9.5-10.5 | Medium | muted |
| Column header, status bar | 10.5 | Semi Bold / Medium | header muted, turns secondary on hover |
| Tooltip, error detail, secondary button | 11.5 | Medium / Regular / Semi Bold | |
| Sidebar item, tab title | 12.0 | Medium | |
| File name, menu item, path field, rename editor | 12.5 | Medium; folders Semi Bold | selected name uses `selection_text` |
| Empty-state title | 14.0 | Semi Bold | |
| Quick Look title | 15.5 | Semi Bold | |

Sentence case for every string except the tracked small-caps section labels and
the `UNFORGETTABLE` wordmark. Use the ellipsis character, middle dot separators
and the same punctuation as existing copy.

## Geometry

The layout grid is 4 px; the common increments are 4, 6, 8, 10, 12, 14, 16, 20,
24. Shared chrome metrics live in `ui_geometry.h`:

- Title bar 46 px; wordmark starts at 18 px, tabs at 184 px; window controls 46 px wide.
- Toolbar 56 px, 30 px icon buttons, 4 px gap, 16 px side padding.
- Sidebar default 236 px (min 190, max 520); items 32 px, drives 44 px, headers 28 px.
- Status bar 28 px. File rows 34 px, list header 32 px, 16 px horizontal padding.
- Pane header 34 px, split gutter 8 px, minimum pane width 260 px.

Radii ladder: 2 px progress/scroll thumbs, 5 px inline editor and logo fallback,
6 px rows and menu item hover, 7 px icon buttons and retry, 8 px tabs, path pill
and tooltips, 9 px menus and path suggestions, 10 px preview cards, 16 px Quick
Look panel, 18 px media tile. Pills and circular controls use half their height.
Do not invent an intermediate radius.

Borders are 1 px drawn on half-pixel lines (`x + 0.5`, `bottom - 0.5`). Focus and
drop outlines are 1.5 px accent, inset 1-2 px from the fill. Floating surfaces
reuse the layered shadow: 6 rings for menus, 3 for tooltips, spread growth plus a
low-alpha `theme.shadow`.

## Chrome and component recipes

- **Title bar**: chrome fill, hairline bottom border, mark at 18 px, tracked
  wordmark, tabs beginning at 184 px. Caption buttons are square 46 px hit areas;
  close uses `danger` and `on_danger` on hover. Inactive windows mute the wordmark
  and glyphs rather than changing the surface.
- **Tabs**: 32 px tall, 7 px from the top, 4 px gaps, 112-210 px wide, 8 px radius.
  Active tab uses `content` so it merges with the pane; hover and press use
  `hover`/`active`. Close is an 18 px glyph area with a 5 px radius. A keyboard
  focus ring is a 1.5 px accent outline inset 2 px.
- **Toolbar**: icon buttons are 30 px with 7 px radius; hover `hover`, press
  `active`. The address pill is 32 px tall with an 8 px radius and `raised` or
  `content` fill plus `border`. Suggestions reuse the menu surface, heading
  style and selected-row fill (`accent_soft` + accent icon/text).
- **Sidebar**: chrome-adjacent fill, hairline right border, 10 px side padding.
  Items 32 px with 7 px radius; active uses `accent_soft`, icon and label accent;
  hover uses `hover`. Section labels are 9 px Semi Bold tracked, muted. Favorites
  use the warning tone for the star only. Drive usage is a 2.5 px track with an
  accent fill.
- **List**: content fill, 8 px side margin, rows 34 px with 6 px radius, 1 px
  vertical inset. Selection is `selection`; selected + hover mixes 24% hover.
  Hover alone uses `hover`. Drop target is `accent_soft` with a 1.5 px accent
  outline. Header labels are 10.5 px Semi Bold, muted, with a small sort caret.
  Thumbnails sit in a 24 px slot; unsupported entries keep the icon.
- **Menus**: `raised` fill, `border_strong`, 9 px radius, 6 px padding, 34 px
  rows, 27 px heading/footer, 9 px separators, 244-380 px wide, 8 px from the
  window edge. Icons in a 34 px column, shortcuts 10.5 px muted. Hover or keyboard
  selection fills the row with `hover` and a 6 px radius; checked items use accent.
- **Quick Look**: centered, max 800 x 540, 16 px radius, `raised` fill, strong
  border and layered shadow. 24 px padding, 34 px media tile with `accent_soft`,
  15.5 px title, footer separated by a hairline, 10.5 px muted hints.
- **Tooltip**: max 520 px wide, 30 px tall, 8 px radius, 11.5 px Medium text,
  `raised` fill, `border_strong`, 3-ring shadow, 550 ms delay, dismissed by any
  click, wheel, key, drag or menu.
- **Status bar**: chrome fill with a top hairline, 10.5 px metadata, action
  feedback appears for 3.2 s and is published as a live region.
- **Empty/error/loading states**: centered, one 30-40 px icon, 14 px Semi Bold
  title, up to 440 px of 11.5 px muted explanation, and a real 7 px-radius action
  only when an action exists. No illustrations and no celebratory copy.
- **Scrollbars**: slim rounded thumbs from `scrollbar`/`scrollbar_hover`, no
  arrows, no track fill; the hit area may be wider than the visible thumb.

## Icons

`draw_icon` renders 24-unit geometry scaled into a square box, usually at
14-18 px with stroke 1.2-1.35. Use the existing enum and visual family: 1.5-2 px
round joins, outline-first, no filled pictograms except status dots and stars.
Add a glyph to `icons.cpp` and `icons.h`; match the current optical weight rather
than importing an SVG set.

## States and interaction

Every interactive element needs default, hover, pressed, keyboard focus and
disabled states, plus selected where selection exists. Hover changes a surface or
a text tone, never geometry. Pressed is transient and darker than hover. Disabled
uses muted text and no hover reaction; do not fake disabled with opacity.

Hit targets are at least 28 px, preferably 30-34 px. Rows, tabs and sidebar items
span their full width. Keyboard focus is always visible and uses accent. When a
popup or Quick Look is open it owns the keyboard; any other command closes it
first. Do not add hover-only actions that have no keyboard or UIA equivalent.

## Motion

There is no animation framework and no compositor. Do not add decorative
transitions. Existing timing is deliberate: 250 ms search debounce, 350 ms watch
debounce, 550 ms tooltip delay, 530 ms caret blink, 3.2 s status message, 700 ms
drop refresh, 800 ms spring-open. New timing must be a named constant in the
owning component and must not block the UI thread. Motion, if ever needed, is a
short ease on opacity or a surface tone - never a moving layout.

## Copy and localization

All user-visible English strings go through `core::tr`, including labels that are
currently English-only, so Spanish can follow. Spanish lives in the localization
table; keep both languages exact, sentence case and free of exclamation marks.
Counts use `count_message`. Shortcut hints use the platform spelling (`Ctrl`,
`Alt`, `Shift`, `Enter`, `Esc`, `Del`) with middle dots. Never ship a new string
that exists only in a screenshot or a menu.

## Accessibility

- Publish every new control and row in the UI Automation snapshot with a stable
  id, localized name, correct control type and bounds.
- Expose state: selected, focused, expanded, checked/toggled, value, position and
  count where they apply. Interactive elements are actionable.
- Keep names on the UI thread and rebuild the immutable snapshot only on
  structure change; never rebuild once per paint.
- Do not remove the focus ring, the accessible name, or keyboard access to save
  space. A control with no keyboard path is not finished.
- Verify contrast against the theme background in dark and light, and provide a
  usable high-contrast path through system colors.
- Announce status changes through the existing polite live region.

## DPI and resizing

The renderer works in DIPs; do not scale constants again by DPI. Clamp widths
with the shared minima, ellipsize text through the renderer's measured width,
and keep floating surfaces inside the window with an 8 px margin. At narrow
widths hide secondary chrome (as the toolbar and tabs already do) instead of
letting elements overlap. Rebuild layouts on resize, theme change and font
change, not during paint.

## Definition of done

Before calling UI work finished:

1. Screenshot or inspect the change in dark, light and high contrast at 100% and
   150% scaling.
2. Confirm every color comes from `Theme`, every size from a named constant or
   `ui_geometry.h`, and every string from `core::tr`.
3. Exercise the full state set with mouse, keyboard and UI Automation.
4. Build Release and run the core suite; run the UI suite when interaction
   changed.
5. Update `README.md` for user-visible behavior and `PRODUCT.md` only if the
   product intent changed.
6. Commit the change with the rest of the verified work, and leave the tree clean.
