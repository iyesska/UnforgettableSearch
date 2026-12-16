#pragma once

#include "ui/rendering/renderer.h"
#include "ui/theme/theme.h"
#include "ui/ui_geometry.h"

#include <functional>

namespace uf::ui {

class TitleBar {
public:
    struct Callbacks {
        std::function<void()> minimize;
        std::function<void()> toggle_maximize;
        std::function<void()> close;
    };

    void SetCallbacks(Callbacks callbacks);
    void Layout(D2D1_RECT_F bounds);
    void Paint(Renderer& renderer, const Theme& theme, bool maximized, bool active);

    bool OnMouseMove(float x, float y);
    bool OnMouseDown(float x, float y);
    bool OnMouseUp(float x, float y);
    void OnMouseLeave();

    [[nodiscard]] bool IsCaptionPoint(float x, float y) const;
    [[nodiscard]] bool IsButtonPoint(float x, float y) const;
    [[nodiscard]] D2D1_RECT_F bounds() const noexcept;
    [[nodiscard]] D2D1_RECT_F minimize_rect() const;
    [[nodiscard]] D2D1_RECT_F maximize_rect() const;
    [[nodiscard]] D2D1_RECT_F close_rect() const;

private:
    enum class Control {
        None,
        Minimize,
        Maximize,
        Close,
    };

    [[nodiscard]] Control HitTest(float x, float y) const;
    [[nodiscard]] D2D1_RECT_F ControlRect(Control control) const;

    D2D1_RECT_F bounds_{};
    Control hovered_ = Control::None;
    Control pressed_ = Control::None;
    Callbacks callbacks_;
};

} // namespace uf::ui
