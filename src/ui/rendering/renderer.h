#pragma once

#include <windows.h>

#include <d2d1.h>
#include <dwrite.h>
#include <dwrite_3.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace uf::ui {

struct TextKey {
    int size_tenths = 0;
    int weight = 0;
    int text_align = 0;
    int paragraph_align = 0;
    bool wrap = false;

    [[nodiscard]] bool operator==(const TextKey&) const = default;
};

struct TextKeyHash {
    std::size_t operator()(const TextKey& key) const noexcept;
};

class Renderer {
public:
    Renderer();
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool Initialize(HWND window, std::wstring& error);
    void Shutdown();

    void Resize(UINT width_px, UINT height_px, float dpi);
    void RecreateTarget();

    bool Begin(D2D1_COLOR_F clear_color);
    bool End();

    [[nodiscard]] ID2D1HwndRenderTarget* target() const noexcept;
    [[nodiscard]] ID2D1Factory* d2d_factory() const noexcept;
    [[nodiscard]] IDWriteFactory* dwrite_factory() const noexcept;
    [[nodiscard]] IDWriteFontCollection* font_collection() const noexcept;

    ID2D1SolidColorBrush* brush(D2D1_COLOR_F color);
    IDWriteTextFormat* text_format(float size, DWRITE_FONT_WEIGHT weight,
                                   DWRITE_TEXT_ALIGNMENT text_align = DWRITE_TEXT_ALIGNMENT_LEADING,
                                   DWRITE_PARAGRAPH_ALIGNMENT paragraph_align =
                                       DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                   bool wrap = false);

    void draw_text(std::wstring_view text, D2D1_RECT_F rect, float size, DWRITE_FONT_WEIGHT weight,
                   D2D1_COLOR_F color,
                   DWRITE_TEXT_ALIGNMENT text_align = DWRITE_TEXT_ALIGNMENT_LEADING,
                   DWRITE_PARAGRAPH_ALIGNMENT paragraph_align =
                       DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                   bool wrap = false);

    void draw_tracked_text(std::wstring_view text, D2D1_RECT_F rect, float size,
                           DWRITE_FONT_WEIGHT weight, D2D1_COLOR_F color, float tracking,
                           DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);

    [[nodiscard]] float measure_text(std::wstring_view text, float size,
                                     DWRITE_FONT_WEIGHT weight) const;
    /// Height of wrapped text at the given width, used by scrolling previews.
    [[nodiscard]] float measure_wrapped_text_height(std::wstring_view text, float max_width,
                                                    float size,
                                                    DWRITE_FONT_WEIGHT weight) const;
    [[nodiscard]] Microsoft::WRL::ComPtr<IDWriteTextLayout>
    create_layout(std::wstring_view text, float size, DWRITE_FONT_WEIGHT weight) const;

    [[nodiscard]] ID2D1Bitmap* logo_bitmap(bool use_light_theme) const noexcept;
    [[nodiscard]] Microsoft::WRL::ComPtr<ID2D1Bitmap> create_bitmap_from_hicon(HICON icon);
    /// Copies premultiplied BGRA pixels into a device bitmap. The buffer is
    /// copied, so the caller may release it immediately.
    [[nodiscard]] Microsoft::WRL::ComPtr<ID2D1Bitmap>
    create_bitmap_from_pixels(const std::uint8_t* pixels, std::uint32_t width,
                              std::uint32_t height, std::uint32_t stride);
    [[nodiscard]] std::uint64_t target_generation() const noexcept;
    [[nodiscard]] float width() const noexcept;
    [[nodiscard]] float height() const noexcept;
    [[nodiscard]] float dpi() const noexcept;
    [[nodiscard]] bool custom_font_loaded() const noexcept;

    void push_clip(D2D1_RECT_F rect);
    void pop_clip();

private:
    bool create_target();
    bool load_fonts(std::wstring& error);
    bool load_logo(std::wstring& error);

    HWND window_ = nullptr;
    UINT pixel_width_ = 1;
    UINT pixel_height_ = 1;
    float dpi_ = 96.0f;
    float width_dip_ = 1.0f;
    float height_dip_ = 1.0f;
    std::uint32_t clip_depth_ = 0;
    std::uint64_t target_generation_ = 0;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2d_factory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_factory_;
    Microsoft::WRL::ComPtr<IDWriteFactory5> dwrite_factory5_;
    Microsoft::WRL::ComPtr<IDWriteFontCollection> font_collection_;
    Microsoft::WRL::ComPtr<IDWriteInMemoryFontFileLoader> memory_font_loader_;
    std::vector<Microsoft::WRL::ComPtr<IDWriteFontFile>> font_files_;
    std::wstring font_family_;
    bool custom_font_loaded_ = false;

    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> target_;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic_factory_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> logo_light_theme_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> logo_dark_theme_;

    std::unordered_map<std::uint32_t, Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>> brushes_;
    std::unordered_map<TextKey, Microsoft::WRL::ComPtr<IDWriteTextFormat>, TextKeyHash>
        text_formats_;
};

} // namespace uf::ui
