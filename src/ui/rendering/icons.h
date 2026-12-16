#pragma once

#include "ui/rendering/renderer.h"

#include <d2d1.h>

namespace uf::ui {

enum class Icon {
    None,
    Home,
    Desktop,
    Downloads,
    Documents,
    Pictures,
    Music,
    Videos,
    Folder,
    File,
    Drive,
    Back,
    Forward,
    Up,
    Refresh,
    Search,
    ChevronLeft,
    ChevronRight,
    ChevronDown,
    ChevronUp,
    Gear,
    Pencil,
    Check,
    Plus,
    Close,
    Minimize,
    Maximize,
    Restore,
    External,
    Copy,
    Star,
    Info,
    Alert,
    Split,
    Network,
    Cloud,
    Play,
    Pause,
    Previous,
    Next,
    StepBack,
    StepForward,
    Volume,
    VolumeMuted,
    Fullscreen,
    ExitFullscreen,
    Grid,
    Fit,
    Rotate,
    Slideshow,
    Loop,
    Marker,
    Chapters,
    Subtitles,
    AudioTrack,
    More,
};

void draw_icon(Renderer& renderer, Icon icon, D2D1_RECT_F bounds, D2D1_COLOR_F color,
               float stroke = 1.35f);

} // namespace uf::ui
