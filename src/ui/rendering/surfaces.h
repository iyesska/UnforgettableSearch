#pragma once

#include "ui/rendering/renderer.h"
#include "ui/theme/theme.h"

#include <d2d1.h>

#include <algorithm>

namespace uf::ui {

inline D2D1_COLOR_F surface_alpha(D2D1_COLOR_F color, float alpha) {
    color.a = std::clamp(color.a * alpha, 0.0f, 1.0f);
    return color;
}

/// The layered shadow used by menus, tooltips, timeline previews and the info
/// panel. Rings grow by 1.8 DIP and fade as they move away from the surface.
inline void paint_floating_shadow(Renderer& renderer, D2D1_RECT_F rect, int rings,
                                  const Theme& theme, float radius) {
    ID2D1HwndRenderTarget* target = renderer.target();
    if (target == nullptr) {
        return;
    }
    for (int ring = rings; ring >= 1; --ring) {
        const float spread = static_cast<float>(ring) * 1.8f;
        const D2D1_RECT_F expanded = D2D1::RectF(rect.left - spread, rect.top - spread + 1.0f,
                                                 rect.right + spread, rect.bottom + spread + 2.0f);
        const float alpha = 0.10f / static_cast<float>(ring);
        if (ID2D1SolidColorBrush* brush = renderer.brush(surface_alpha(theme.shadow, alpha))) {
            target->FillRoundedRectangle(
                D2D1::RoundedRect(expanded, radius + spread * 0.5f, radius + spread * 0.5f),
                brush);
        }
    }
}

/// Raised card with hairline border, drawn above the content it belongs to.
inline void paint_floating_surface(Renderer& renderer, D2D1_RECT_F rect, int rings,
                                   const Theme& theme, float radius) {
    ID2D1HwndRenderTarget* target = renderer.target();
    if (target == nullptr) {
        return;
    }
    paint_floating_shadow(renderer, rect, rings, theme, radius);
    if (ID2D1SolidColorBrush* fill = renderer.brush(theme.raised)) {
        target->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), fill);
    }
    if (ID2D1SolidColorBrush* border = renderer.brush(theme.border_strong)) {
        target->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(rect.left + 0.5f, rect.top + 0.5f, rect.right - 0.5f,
                                          rect.bottom - 0.5f),
                              radius, radius),
            border, 1.0f);
    }
}

} // namespace uf::ui
