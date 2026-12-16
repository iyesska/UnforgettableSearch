#pragma once

#include <d2d1.h>

#include <algorithm>

namespace uf::ui {

struct Modifiers {
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
};

inline bool contains(D2D1_RECT_F rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

inline bool contains(D2D1_RECT_F rect, D2D1_POINT_2F point) {
    return contains(rect, point.x, point.y);
}

inline D2D1_RECT_F inset(D2D1_RECT_F rect, float amount) {
    return D2D1::RectF(rect.left + amount, rect.top + amount, rect.right - amount,
                       rect.bottom - amount);
}

inline D2D1_RECT_F inset(D2D1_RECT_F rect, float horizontal, float vertical) {
    return D2D1::RectF(rect.left + horizontal, rect.top + vertical, rect.right - horizontal,
                       rect.bottom - vertical);
}

inline float rect_width(D2D1_RECT_F rect) {
    return std::max(0.0f, rect.right - rect.left);
}

inline float rect_height(D2D1_RECT_F rect) {
    return std::max(0.0f, rect.bottom - rect.top);
}

inline D2D1_RECT_F translated(D2D1_RECT_F rect, float dx, float dy) {
    return D2D1::RectF(rect.left + dx, rect.top + dy, rect.right + dx, rect.bottom + dy);
}

// Chrome. The launcher keeps the family title bar and status bar; the body is
// a single search surface rather than a file pane.
constexpr float kTitleBarHeight = 46.0f;
constexpr float kTitleBarTabsLeft = 184.0f;
constexpr float kTitleBarControlsWidth = 138.0f;
constexpr float kStatusBarHeight = 28.0f;

// Launcher search area.
constexpr float kSearchSidePadding = 20.0f;
constexpr float kSearchTopPadding = 16.0f;
constexpr float kSearchHeight = 40.0f;
constexpr float kSearchRadius = 20.0f;
constexpr float kSearchIconSize = 18.0f;
constexpr float kSearchTextLeft = 46.0f;
constexpr float kSearchTextRightPadding = 16.0f;

// Filter chips.
constexpr float kChipHeight = 28.0f;
constexpr float kChipRadius = 14.0f;
constexpr float kChipGap = 8.0f;
constexpr float kChipTopPadding = 12.0f;
constexpr float kChipSidePadding = 12.0f;
constexpr float kChipIconSize = 14.0f;
constexpr float kChipTextGap = 6.0f;

// Results.
constexpr float kListSideMargin = 8.0f;
constexpr float kListSidePadding = 16.0f;
constexpr float kListHeaderHeight = 32.0f;
constexpr float kRowHeight = 34.0f;
constexpr float kRowRadius = 6.0f;
constexpr float kRowInset = 1.0f;
constexpr float kRowIconSize = 16.0f;
constexpr float kRowIconColumn = 28.0f;
constexpr float kRowGap = 10.0f;
constexpr float kSectionRowHeight = 28.0f;
constexpr float kScrollbarWidth = 8.0f;
constexpr float kScrollThumbMin = 32.0f;

// Right detail panel.
constexpr float kDetailWidth = 280.0f;
constexpr float kDetailMinWidth = 260.0f;
constexpr float kDetailMaxWidth = 360.0f;
constexpr float kDetailPadding = 24.0f;
constexpr float kDetailMediaTile = 34.0f;
constexpr float kDetailCardRadius = 10.0f;

// Options page. The launcher reuses its list conventions for settings rows.
constexpr float kOptionsMaxWidth = 720.0f;
constexpr float kOptionsSidePadding = 20.0f;
constexpr float kOptionsHeaderHeight = 64.0f;
constexpr float kOptionsRowHeight = 34.0f;
constexpr float kOptionsHeadingHeight = 28.0f;
constexpr float kOptionsRowPadding = 12.0f;
constexpr float kOptionsControlSize = 16.0f;
constexpr float kOptionsBackSize = 30.0f;
constexpr float kOptionsAddButtonWidth = 56.0f;

// Floating surfaces.
constexpr float kMenuRadius = 9.0f;
constexpr float kMenuPadding = 6.0f;
constexpr float kMenuRowHeight = 34.0f;
constexpr float kMenuHeadingHeight = 27.0f;
constexpr float kMenuSeparator = 9.0f;
constexpr float kMenuMinWidth = 244.0f;
constexpr float kMenuMaxWidth = 380.0f;
constexpr float kMenuEdgeMargin = 8.0f;

// The launcher settings menu carries the whole settings surface, so it uses a
// denser row than the file-manager context menu to fit a 620 DIP window.
constexpr float kMenuLauncherWidth = 272.0f;
constexpr float kMenuLauncherRowHeight = 30.0f;
constexpr float kMenuLauncherHeadingHeight = 27.0f;

// Buttons.
constexpr float kButtonHeight = 28.0f;
constexpr float kButtonRadius = 7.0f;
constexpr float kButtonSidePadding = 12.0f;

// Window.
constexpr float kLauncherMinWidth = 720.0f;
constexpr float kLauncherMinHeight = 480.0f;
constexpr float kLauncherDefaultWidth = 880.0f;
constexpr float kLauncherDefaultHeight = 620.0f;
constexpr float kLauncherMaxWidth = 1200.0f;
constexpr float kLauncherMaxHeight = 900.0f;

} // namespace uf::ui
