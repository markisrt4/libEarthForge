#pragma once
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <ft2build.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include FT_FREETYPE_H

namespace earthforge {
/** @brief Rasterized panel label in RGBA pixel format. */
struct Label {
    int width = 0;                    ///< Raster width in pixels.
    static constexpr int height = 24; ///< Fixed raster height.
    std::vector<unsigned char> rgba;  ///< Packed RGBA pixels.
};

/** @brief Own FreeType resources and cache rasterized panel labels. */
class PanelFont {
    FT_Library library_ = nullptr;
    FT_Face face_ = nullptr;
    /// Cached label associated with its original text.
    struct Entry {
        std::string text;
        Label label;
    };
    std::array<Entry, 64> cache_;
    unsigned next_ = 0;

  public:
    /** @brief Initialize FreeType and select an available host font. */
    PanelFont() {
        if (FT_Init_FreeType(&library_))
            return;
        const std::string prefix = SDL_getenv("PREFIX") ? SDL_getenv("PREFIX") : "/usr";
        const auto titillium = prefix + "/share/fonts/TitilliumWeb-Regular.ttf";
        const auto sans = prefix + "/share/fonts/TTF/DejaVuSans.ttf";
        const char* paths[] = {SDL_getenv("EARTHFORGE_UI_FONT"),
                               titillium.c_str(),
                               "/system/fonts/Roboto-Regular.ttf",
                               sans.c_str(),
                               "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                               "C:/Windows/Fonts/segoeui.ttf",
                               "/System/Library/Fonts/Helvetica.ttc"};
        for (auto path : paths) {
            if (path && !FT_New_Face(library_, path, 0, &face_)) {
                if (!FT_Set_Pixel_Sizes(face_, 0, 17))
                    return;
                FT_Done_Face(face_);
                face_ = nullptr;
            }
        }
    }
    /** @brief Release font and FreeType resources. */
    ~PanelFont() {
        if (face_)
            FT_Done_Face(face_);
        if (library_)
            FT_Done_FreeType(library_);
    }
    /// Font resources cannot be copied.
    PanelFont(const PanelFont&) = delete;
    /// Font resources cannot be copy-assigned.
    PanelFont& operator=(const PanelFont&) = delete;

    /** @brief Rasterize or retrieve a cached label.
     * @param text Label text, limited to 96 bytes.
     * @return Borrowed cached label, or null when unavailable. Cache reuse may invalidate it.
     */
    const Label* render(std::string_view text) {
        if (!face_ || text.empty())
            return nullptr;
        text = text.substr(0, 96);
        for (const auto& entry : cache_)
            if (entry.text == text)
                return &entry.label;
        auto& entry = cache_[next_++ % cache_.size()];
        entry.text = text;
        auto& out = entry.label;
        out.width = 512;
        out.rgba.resize(out.width * Label::height * 4);
        constexpr unsigned char bg[] = {15, 22, 32, 255}, fg[] = {223, 230, 240};
        for (std::size_t i = 0; i < out.rgba.size(); ++i)
            out.rgba[i] = bg[i % 4];
        int pen = 0;
        for (unsigned char c : text) {
            if (pen >= out.width)
                break;
            if (FT_Load_Char(face_, c, FT_LOAD_RENDER | FT_LOAD_NO_BITMAP))
                continue;
            const auto glyph = face_->glyph;
            const auto& b = glyph->bitmap;
            if (b.pixel_mode == FT_PIXEL_MODE_GRAY)
                for (int row = 0; row < int(b.rows); ++row)
                    for (int col = 0; col < int(b.width); ++col) {
                        const int x = pen + glyph->bitmap_left + col;
                        const int y = 17 - glyph->bitmap_top + row;
                        if (x < 0 || x >= out.width || y < 0 || y >= Label::height)
                            continue;
                        const int a = b.buffer[row * b.pitch + col];
                        for (int k = 0; k < 3; ++k)
                            out.rgba[(y * out.width + x) * 4 + k] =
                                bg[k] + (fg[k] - bg[k]) * a / 255;
                    }
            pen += int(glyph->advance.x >> 6);
        }
        return &out;
    }
};
// GL 3.3 and GLES 3 both support framebuffer blits. Use the read target
// only, leaving the backend's program, VAO and texture units intact.
/** @brief Draw panel labels through a temporary OpenGL read framebuffer. */
class LabelBlitter {
    using U = unsigned;
    template <class Fn> static Fn proc(const char* name) {
        auto p = SDL_GL_GetProcAddress(name);
        if (!p)
            throw std::runtime_error(name);
        return reinterpret_cast<Fn>(p);
    }
    using Names = void (*)(int, U*);
    using Bind = void (*)(U, U);
    using Delete = void (*)(int, const U*);
    Bind framebuffer_ = proc<Bind>("glBindFramebuffer");
    Bind texture_ = proc<Bind>("glBindTexture");
    Bind buffer_ = proc<Bind>("glBindBuffer");
    void (*store_)(U, int) = proc<decltype(store_)>("glPixelStorei");
    void (*upload_)(U, int, int, int, int, int, U, U,
                    const void*) = proc<decltype(upload_)>("glTexSubImage2D");
    void (*blit_)(int, int, int, int, int, int, int, int, U,
                  U) = proc<decltype(blit_)>("glBlitFramebuffer");
    Delete delete_fb_ = proc<Delete>("glDeleteFramebuffers");
    Delete delete_tex_ = proc<Delete>("glDeleteTextures");
    static constexpr U read_fb = 0x8CA8, tex = 0x0DE1, unpack = 0x88EC;
    static constexpr U layout[] = {0x0CF2, 0x0CF3, 0x0CF4, 0x0CF5};
    int old_fb_, old_tex_, old_unpack_, previous_[4];
    U fb_, texture_id_;

  public:
    /** @brief Allocate blit resources and save current GL state. */
    LabelBlitter() {
        auto query = proc<void (*)(U, int*)>("glGetIntegerv");
        auto allocate =
            proc<void (*)(U, int, int, int, int, int, U, U, const void*)>("glTexImage2D");
        auto attach = proc<void (*)(U, U, U, U, int)>("glFramebufferTexture2D");
        auto gen_fb = proc<Names>("glGenFramebuffers");
        auto gen_texture = proc<Names>("glGenTextures");
        query(0x8CAA, &old_fb_);
        query(0x8069, &old_tex_);
        query(0x88EF, &old_unpack_);
        buffer_(unpack, 0);
        for (int i = 0; i < 4; ++i) {
            query(layout[i], &previous_[i]);
            store_(layout[i], i == 3 ? 4 : 0);
        }
        gen_fb(1, &fb_);
        gen_texture(1, &texture_id_);
        framebuffer_(read_fb, fb_);
        texture_(tex, texture_id_);
        allocate(tex, 0, 0x8058, 512, Label::height, 0, 0x1908, 0x1401, nullptr);
        attach(read_fb, 0x8CE0, tex, texture_id_, 0);
    }
    /** @brief Upload and blit a label into the current draw framebuffer.
     * @param r Destination rectangle in top-left pixel coordinates.
     * @param height Destination framebuffer height.
     * @param label Rasterized label pixels.
     */
    void draw(SDL_Rect r, int height, const Label& label) {
        store_(layout[0], label.width);
        upload_(tex, 0, 0, 0, r.w, r.h, 0x1908, 0x1401, label.rgba.data());
        blit_(0, 0, r.w, r.h, r.x, height - r.y, r.x + r.w, height - r.y - r.h, 0x4000, 0x2600);
    }
    /** @brief Restore saved GL state and release temporary resources. */
    ~LabelBlitter() {
        for (int i = 0; i < 4; ++i)
            store_(layout[i], previous_[i]);
        buffer_(unpack, old_unpack_);
        texture_(tex, old_tex_);
        framebuffer_(read_fb, old_fb_);
        delete_fb_(1, &fb_);
        delete_tex_(1, &texture_id_);
    }
};
} // namespace earthforge
