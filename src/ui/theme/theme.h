#pragma once

#include <d2d1.h>

#include <cstdint>

namespace uf::ui {

inline D2D1_COLOR_F rgb(std::uint32_t value, float alpha = 1.0f) {
    return D2D1::ColorF(static_cast<float>((value >> 16U) & 0xFFU) / 255.0f,
                        static_cast<float>((value >> 8U) & 0xFFU) / 255.0f,
                        static_cast<float>(value & 0xFFU) / 255.0f, alpha);
}

struct Theme {
    bool dark = true;
    bool high_contrast = false;

    D2D1_COLOR_F window;
    D2D1_COLOR_F chrome;
    D2D1_COLOR_F content;
    D2D1_COLOR_F raised;
    D2D1_COLOR_F hover;
    D2D1_COLOR_F active;
    D2D1_COLOR_F border;
    D2D1_COLOR_F border_strong;
    D2D1_COLOR_F text;
    D2D1_COLOR_F text_secondary;
    D2D1_COLOR_F text_muted;
    D2D1_COLOR_F accent;
    D2D1_COLOR_F accent_hover;
    D2D1_COLOR_F accent_soft;
    D2D1_COLOR_F on_accent;
    D2D1_COLOR_F selection;
    D2D1_COLOR_F selection_text;
    D2D1_COLOR_F selection_text_secondary;
    D2D1_COLOR_F danger;
    D2D1_COLOR_F danger_hover;
    D2D1_COLOR_F on_danger;
    D2D1_COLOR_F scrollbar;
    D2D1_COLOR_F scrollbar_hover;
    D2D1_COLOR_F shadow;
    D2D1_COLOR_F warning;
};

Theme make_theme(bool use_light_theme, bool high_contrast = false);

D2D1_COLOR_F mix_color(D2D1_COLOR_F base, D2D1_COLOR_F overlay, float amount);

} // namespace uf::ui
