#pragma once
#include "earthforge/layers/presentation.hpp"
#include "panel_text.hpp"
#include <SDL.h>
#include <algorithm>

namespace earthforge {
// SDL presentation only; commands and state remain in the shared layer contract.
/// SDL frontend for shared layer controls.
struct LayerPanel {
    /// Whether the panel is displayed.
    bool open = false;
    /// Zero-based active page.
    std::size_t page = 0;
    /// Available layer commands.
    std::vector<LayerAction> actions;
    /// @brief Refresh available commands.
    /// @param renderer Borrowed renderer.
    /// @param zoom Current map level.
    void refresh(const RendererIf& renderer, double zoom) {
        actions = layer_actions(renderer, zoom);
    }
    /// @brief Calculate panel bounds.
    /// @param size Framebuffer dimensions.
    /// @return Panel rectangle in pixels.
    static SDL_Rect bounds(Viewport size) {
        return {8, 8, std::max(0, std::min(420, int(size.width_px) - 80)),
                std::max(0, int(size.height_px) - 16)};
    }
    /// Row height in framebuffer pixels.
    static constexpr int row_height = 36;
    /// @brief Calculate page capacity.
    /// @param size Framebuffer dimensions.
    /// @return Number of action rows.
    static std::size_t capacity(Viewport size) {
        return static_cast<std::size_t>(std::max(1, bounds(size).h / row_height - 2));
    }
    /// @brief Keep the page within available actions.
    /// @param size Framebuffer dimensions.
    void clamp_page(Viewport size) {
        page = std::min(page,
                        actions.empty() ? std::size_t{0} : (actions.size() - 1) / capacity(size));
    }
    /// @brief Paint the visible panel.
    /// @tparam Fill Rectangle drawing callback type.
    /// @param size Framebuffer dimensions.
    /// @param fill Callback accepting a rectangle and RGB values.
    template <class Fill> void paint(Viewport size, Fill fill) const {
        if (!open)
            return;
        const auto r = bounds(size);
        if (r.w < 20 || r.h < 3 * row_height)
            return;
        fill(r, 5, 5, 5);
        const auto count = capacity(size);
        for (std::size_t row = 0; row < count + 2; ++row) {
            const int y = r.y + static_cast<int>(row) * row_height;
            fill(SDL_Rect{r.x + 2, y + 2, r.w - 4, row_height - 4}, 35, 42, 52);
            if (row == 0) {
                paint_panel_text("LAYERS - CLOSE", r.x + 10, y + 10, r.x + r.w - 8, fill);
            } else if (row == count + 1) {
                if (page)
                    paint_panel_text("< PREV", r.x + 10, y + 10, r.x + r.w / 2, fill);
                if ((page + 1) * count < actions.size())
                    paint_panel_text("NEXT >", r.x + r.w / 2 + 8, y + 10, r.x + r.w - 8, fill);
            } else if (row <= count) {
                const auto index = page * count + row - 1;
                if (index >= actions.size()) {
                    if (actions.empty() && row == 1)
                        paint_panel_text("NO AVAILABLE LAYERS", r.x + 10, y + 10, r.x + r.w - 8,
                                         fill);
                    continue;
                }
                const auto& action = actions[index];
                const int red = action.visible && *action.visible ? 90 : 150;
                fill(SDL_Rect{r.x + 8, y + 8, 20, 20}, red, 150, 180);
                paint_panel_text(action.label, r.x + 36, y + 10, r.x + r.w - 8, fill);
            }
        }
    }
    /// @brief Dispatch a panel press.
    /// @param x Horizontal pixel coordinate.
    /// @param y Vertical pixel coordinate.
    /// @param size Framebuffer dimensions.
    /// @param renderer Borrowed renderer.
    /// @param zoom Current map level.
    /// @return True when the panel consumes the press.
    bool press(double x, double y, Viewport size, RendererIf& renderer, double zoom) {
        if (!open)
            return false;
        const auto r = bounds(size);
        if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h)
            return false;
        const auto row = static_cast<std::size_t>((y - r.y) / row_height);
        const auto count = capacity(size);
        if (row == 0)
            open = false;
        else if (row == count + 1) {
            if (x < r.x + r.w / 2) {
                if (page)
                    --page;
            } else if ((page + 1) * count < actions.size())
                ++page;
        } else if (row <= count) {
            const auto index = page * count + row - 1;
            if (index < actions.size()) {
                apply_layer_action(renderer, actions[index]);
                refresh(renderer, zoom);
            }
        }
        clamp_page(size);
        return true;
    }
};
} // namespace earthforge
