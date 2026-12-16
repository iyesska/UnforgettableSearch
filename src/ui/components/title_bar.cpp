#include "ui/components/title_bar.h"

#include "ui/rendering/icons.h"

#include <array>
#include <utility>

namespace uf::ui {
namespace {
constexpr float kButtonWidth = 46.0f;
constexpr float kMarkSize = 24.0f;
}

void TitleBar::SetCallbacks(Callbacks callbacks) {
    callbacks_ = std::move(callbacks);
}

void TitleBar::Layout(D2D1_RECT_F bounds) {
    bounds_ = bounds;
}

void TitleBar::Paint(Renderer& renderer, const Theme& theme, bool maximized, bool active) {
    ID2D1HwndRenderTarget* target = renderer.target();
    if (target == nullptr) {
        return;
    }

    ID2D1SolidColorBrush* background = renderer.brush(theme.chrome);
    ID2D1SolidColorBrush* border = renderer.brush(theme.border);
    if (background != nullptr) {
        target->FillRectangle(bounds_, background);
    }
    if (border != nullptr) {
        target->DrawLine(D2D1::Point2F(bounds_.left, bounds_.bottom - 0.5f),
                         D2D1::Point2F(bounds_.right, bounds_.bottom - 0.5f), border, 1.0f);
    }

    const D2D1_RECT_F mark_rect = D2D1::RectF(bounds_.left + 18.0f,
                                             bounds_.top + (kTitleBarHeight - kMarkSize) * 0.5f,
                                             bounds_.left + 18.0f + kMarkSize,
                                             bounds_.top + (kTitleBarHeight - kMarkSize) * 0.5f +
                                                 kMarkSize);
    if (ID2D1Bitmap* mark = renderer.logo_bitmap(!theme.dark)) {
        // The mark carries its own alpha and is tinted for the active theme, so
        // it sits directly on the chrome with no tile behind it.
        target->DrawBitmap(mark, mark_rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                           nullptr);
    } else {
        ID2D1SolidColorBrush* tile = renderer.brush(theme.accent_soft);
        if (tile != nullptr) {
            target->FillRoundedRectangle(
                D2D1::RoundedRect(mark_rect, 5.0f, 5.0f), tile);
        }
        renderer.draw_text(L"U", mark_rect, 12.0f, DWRITE_FONT_WEIGHT_EXTRA_BOLD, theme.accent,
                           DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    const D2D1_RECT_F wordmark_rect =
        D2D1::RectF(mark_rect.right + 10.0f, bounds_.top,
                    bounds_.left + kTitleBarTabsLeft - 4.0f, bounds_.bottom);
    renderer.draw_tracked_text(L"UNFORGETTABLE", wordmark_rect, 9.0f,
                               DWRITE_FONT_WEIGHT_SEMI_BOLD,
                               active ? theme.text_secondary : theme.text_muted, 1.6f);

    const std::array<Control, 3> controls{ Control::Minimize, Control::Maximize, Control::Close };
    for (Control control : controls) {
        const D2D1_RECT_F rect = ControlRect(control);
        const bool hovered = hovered_ == control;
        const bool pressed = pressed_ == control;
        const bool is_close = control == Control::Close;

        if (hovered || pressed) {
            D2D1_COLOR_F fill = is_close ? theme.danger : theme.hover;
            if (is_close && pressed) {
                fill = theme.danger_hover;
            } else if (pressed) {
                fill = theme.active;
            }
            if (ID2D1SolidColorBrush* brush = renderer.brush(fill)) {
                target->FillRectangle(rect, brush);
            }
        }

        D2D1_COLOR_F glyph = active ? theme.text_secondary : theme.text_muted;
        if (is_close && (hovered || pressed)) {
            glyph = theme.on_danger;
        } else if (hovered) {
            glyph = theme.text;
        }

        const float glyph_size = 10.0f;
        const D2D1_RECT_F glyph_rect = D2D1::RectF(
            rect.left + (kButtonWidth - glyph_size) * 0.5f,
            rect.top + (kTitleBarHeight - glyph_size) * 0.5f,
            rect.left + (kButtonWidth + glyph_size) * 0.5f,
            rect.top + (kTitleBarHeight + glyph_size) * 0.5f);

        Icon icon = Icon::Close;
        if (control == Control::Minimize) {
            icon = Icon::Minimize;
        } else if (control == Control::Maximize) {
            icon = maximized ? Icon::Restore : Icon::Maximize;
        }
        draw_icon(renderer, icon, glyph_rect, glyph, 1.0f);
    }
}

bool TitleBar::OnMouseMove(float x, float y) {
    const Control control = HitTest(x, y);
    if (control == hovered_) {
        return false;
    }
    hovered_ = control;
    return true;
}

bool TitleBar::OnMouseDown(float x, float y) {
    const Control control = HitTest(x, y);
    pressed_ = control;
    return control != Control::None;
}

bool TitleBar::OnMouseUp(float x, float y) {
    const Control control = HitTest(x, y);
    const Control pressed = pressed_;
    pressed_ = Control::None;
    if (control == Control::None || control != pressed) {
        return pressed != Control::None;
    }

    switch (control) {
    case Control::Minimize:
        if (callbacks_.minimize) {
            callbacks_.minimize();
        }
        break;
    case Control::Maximize:
        if (callbacks_.toggle_maximize) {
            callbacks_.toggle_maximize();
        }
        break;
    case Control::Close:
        if (callbacks_.close) {
            callbacks_.close();
        }
        break;
    case Control::None:
        break;
    }
    return true;
}

void TitleBar::OnMouseLeave() {
    hovered_ = Control::None;
    pressed_ = Control::None;
}

bool TitleBar::IsCaptionPoint(float x, float y) const {
    return contains(bounds_, x, y) && !IsButtonPoint(x, y);
}

bool TitleBar::IsButtonPoint(float x, float y) const {
    return HitTest(x, y) != Control::None;
}

D2D1_RECT_F TitleBar::bounds() const noexcept {
    return bounds_;
}

D2D1_RECT_F TitleBar::minimize_rect() const {
    return ControlRect(Control::Minimize);
}

D2D1_RECT_F TitleBar::maximize_rect() const {
    return ControlRect(Control::Maximize);
}

D2D1_RECT_F TitleBar::close_rect() const {
    return ControlRect(Control::Close);
}

TitleBar::Control TitleBar::HitTest(float x, float y) const {
    if (!contains(bounds_, x, y)) {
        return Control::None;
    }
    for (Control control : { Control::Close, Control::Maximize, Control::Minimize }) {
        if (contains(ControlRect(control), x, y)) {
            return control;
        }
    }
    return Control::None;
}

D2D1_RECT_F TitleBar::ControlRect(Control control) const {
    float right = bounds_.right;
    if (control == Control::Close) {
        return D2D1::RectF(right - kButtonWidth, bounds_.top, right, bounds_.bottom);
    }
    right -= kButtonWidth;
    if (control == Control::Maximize) {
        return D2D1::RectF(right - kButtonWidth, bounds_.top, right, bounds_.bottom);
    }
    if (control == Control::Minimize) {
        right -= kButtonWidth;
        return D2D1::RectF(right - kButtonWidth, bounds_.top, right, bounds_.bottom);
    }
    return {};
}

} // namespace uf::ui
