#include "../../src/backends/surface.hpp"
#include "../failure.hpp"
#include "earthforge/layers/presentation.hpp"

using namespace earthforge;

namespace {
struct Renderer final : RendererIf {
    bool enabled = true;
    unsigned changes = 0;
    double scale = 1;
    RendererCapabilities capabilities() const noexcept override { return {}; }
    CameraIf* camera() noexcept override { return nullptr; }
    bool submit_frame(Viewport, const BoundarySnapshot*, std::span<const OverlayPrimitive>,
                      std::size_t) override {
        return true;
    }
    TerrainPresentation terrain_presentation() const override { return {enabled, scale, 1, 10}; }
    bool set_terrain_exaggeration(double value) override {
        scale = value;
        return true;
    }
    std::vector<NativeLayerState> native_layers() const override {
        return {{7, "Satellite", enabled, true}};
    }
    bool toggle_native_layer(unsigned index) override {
        if (index != 7)
            return false;
        ++changes;
        enabled = !enabled;
        return true;
    }
};
} // namespace

int main() {
    using detail::Surface;
    if (Surface{{}, {}, 5}.floor(0) < 45000 || Surface{{}, {}, 1}.floor(20000) < 20000)
        return test_failure(1);
    if (Surface{3000, 800, 2}.floor(0) != 3000 || Surface{800, 800, 5}.floor(0) != 4000)
        return test_failure(2);
    if (Surface{1250, {}, 10}.floor(0) != 1250 || detail::horizon(40000000) < 40000000)
        return test_failure(3);
    if (drawable_coordinate(125, 500, 1000) != 250 || drawable_coordinate(-10, 400, 600) != -15 ||
        panel_row(0, 44, 100, 4, 44) != 1 || panel_row(100, 44, 100, 4, 44) ||
        panel_row(10, 176, 100, 4, 44) || panel_row(-1, 0, 100, 4, 44))
        return test_failure(4);
    if (Surface::lift(1200, 900, 30) != 330 || Surface::lift(1200, 1600, 30) != 0)
        return test_failure(7);
    Renderer renderer;
    const auto actions = layer_actions(renderer, 4);
    if (actions.size() != 5 || !apply_layer_action(renderer, actions[2]) || renderer.scale != 5)
        return test_failure(5);
    if (!apply_layer_action(renderer, actions.back()) || renderer.enabled ||
        !apply_layer_action(renderer, actions.back()) || renderer.changes != 1 ||
        layer_actions(renderer, 4).back().visible != true)
        return test_failure(6);
}
