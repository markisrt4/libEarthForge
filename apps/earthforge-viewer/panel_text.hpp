#pragma once
#include <SDL.h>
#include <string_view>
#ifdef EARTHFORGE_UI_FREETYPE
#include "font.hpp"
#endif

namespace earthforge {
// Small original 3x5 uppercase UI alphabet. Each octal digit encodes one row.
/// @brief Resolve a compact bitmap glyph.
/// @param c Input character.
/// @return Five encoded bitmap rows.
inline std::string_view panel_glyph(char c) {
    if (c >= 'a' && c <= 'z')
        c -= 'a' - 'A';
    constexpr std::string_view letters[] = {
        "25755", "65656", "34443", "65556", "74647", "74644", "34553", "55755", "72227",
        "11152", "55655", "44447", "57755", "57775", "25552", "65644", "25573", "65655",
        "34216", "72222", "55557", "55552", "55575", "55255", "55222", "71247"};
    constexpr std::string_view digits[] = {"75557", "26227", "71247", "71217", "55711",
                                           "74617", "74657", "71111", "75757", "75717"};
    if (c >= 'A' && c <= 'Z')
        return letters[c - 'A'];
    if (c >= '0' && c <= '9')
        return digits[c - '0'];
    if (c == ' ')
        return "00000";
    if (c == ':')
        return "02020";
    if (c == '+')
        return "02720";
    if (c == '-')
        return "00700";
    if (c == '.')
        return "00002";
    if (c == '<')
        return "12421";
    if (c == '>')
        return "42124";
    return "71202";
}
/// @brief Draw clipped bitmap text.
/// @tparam Fill Rectangle drawing callback type.
/// @param text Text to display.
/// @param x Left pixel coordinate.
/// @param y Top pixel coordinate.
/// @param right Exclusive right clipping boundary.
/// @param fill Rectangle and RGB drawing callback.
template <class Fill>
void paint_panel_text(std::string_view text, int x, int y, int right, Fill fill) {
#ifdef EARTHFORGE_UI_FREETYPE
    static PanelFont font;
    if (const auto* label = font.render(text)) {
        const int width = std::min(label->width, right - x);
        if (width > 0)
            fill(SDL_Rect{x, y - 5, width, Label::height}, *label);
        return;
    }
#endif
    constexpr int scale = 3;
    for (char c : text) {
        if (x + 3 * scale > right)
            break;
        const auto glyph = panel_glyph(c);
        for (int row = 0; row < 5; ++row) {
            const int bits = glyph[row] - '0';
            for (int col = 0; col < 3;) {
                if (!(bits & (4 >> col))) {
                    ++col;
                    continue;
                }
                const int start = col++;
                while (col < 3 && (bits & (4 >> col)))
                    ++col;
                fill(SDL_Rect{x + start * scale, y + row * scale, (col - start) * scale, scale},
                     223, 230, 240);
            }
        }
        x += 4 * scale;
    }
}
} // namespace earthforge
