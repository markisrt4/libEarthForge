#pragma once
#include "earthforge/layers/presentation.hpp"
#include <SDL.h>
#include <algorithm>

namespace earthforge {
// SDL presentation only; commands and state remain in the shared layer contract.
struct LayerPanel {
    bool open = false;
    std::size_t page = 0;
    std::vector<LayerAction> actions;
    void refresh(const RendererIf& renderer, double zoom) {
        actions = layer_actions(renderer, zoom);
    }
    static SDL_Rect bounds(Viewport size) {
        return {8, 8, std::max(0, std::min(420, int(size.width_px) - 80)),
                std::max(0, int(size.height_px) - 16)};
    }
    static constexpr int row_height = 36;
    static std::size_t capacity(Viewport size) {
        return static_cast<std::size_t>(std::max(1, bounds(size).h / row_height - 2));
    }
    void clamp_page(Viewport size) {
        page = std::min(page, actions.empty() ? std::size_t{0} :
                        (actions.size() - 1) / capacity(size));
    }
    bool press(double x, double y, Viewport size, RendererIf& renderer, double zoom) {
        if (!open) return false;
        const auto r = bounds(size);
        if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h) return false;
        const auto row = static_cast<std::size_t>((y - r.y) / row_height);
        const auto count = capacity(size);
        if (row == 0) open = false;
        else if (row == count + 1) {
            if (x < r.x + r.w / 2) { if (page) --page; }
            else if ((page + 1) * count < actions.size()) ++page;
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
