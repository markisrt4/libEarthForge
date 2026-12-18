#pragma once
#include "earthforge/interfaces/renderer_if.hpp"
#include <SDL.h>
#include <algorithm>
#include <cstdio>

namespace earthforge {
/** @brief Keyboard editor on the viewer thread. The title shows the active channel values. */
struct ThemeEditor {
    unsigned index = 0;           ///< Selected feature.
    std::uint32_t rgb = 0x5080b0; ///< Editable channels.
    std::string status =
        "Tab feature | RGB +/- Shift | 1-5 presets | Backspace reset"; ///< Title text.

    /** @brief Consume editor keys and queue native changes for the next frame.
     * @param event Key press. @param renderer Active renderer. @return Whether consumed. */
    bool handle(SDL_KeyboardEvent event, RendererIf& renderer) {
        auto theme = renderer.theme();
        const auto key = event.keysym.sym;
        if (key == SDLK_TAB)
            index = (index + 1) % feature_names.size();
        const auto feature = static_cast<MapFeature>(index);
        if (key >= SDLK_1 && key <= SDLK_5)
            theme = Theme::preset(static_cast<Palette>(key - SDLK_1));
        else if (key == SDLK_BACKSPACE)
            theme.reset(feature);
        else if (key == SDLK_r || key == SDLK_g || key == SDLK_b) {
            const unsigned shift = key == SDLK_r ? 16 : key == SDLK_g ? 8 : 0;
            const int delta = (event.keysym.mod & KMOD_SHIFT) ? -8 : 8;
            const unsigned channel = std::clamp(int((rgb >> shift) & 255) + delta, 0, 255);
            rgb = (rgb & ~(255u << shift)) | (channel << shift);
            theme.set(feature, {.rgb = rgb});
        } else if (key != SDLK_TAB)
            return false;
        const auto color = theme.resolve(feature, renderer.camera()->view().zoom_level).rgb;
        rgb = color.value_or(0x5080b0);
        char hex[8];
        std::snprintf(hex, sizeof hex, "#%06x", static_cast<unsigned>(rgb));
        status = std::string(feature_names[index]) + (color ? " " : " default, edit from ") + hex;
        if (!renderer.style_support(feature).color)
            status += " unsupported";
        if (!renderer.set_theme(std::move(theme)))
            status += " (partial theme)";
        return true;
    }
};
} // namespace earthforge
