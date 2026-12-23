#include "../../src/backends/surface.hpp"
#include "earthforge/layers/presentation.hpp"
#include <gmock/gmock.h>

using namespace earthforge;

namespace {
struct Renderer final : RendererIf {
    bool enabled = true;
    MOCK_METHOD(bool, toggle_native_layer, (unsigned), (override));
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
};
} // namespace

TEST(ViewerSurface, FloorAndProjection) {
    using detail::Surface;
    ASSERT_FALSE((Surface{{}, {}, 5}.floor(0) < 45000 || Surface{{}, {}, 1}.floor(20000) < 20000))
        << "case 1";
    ASSERT_FALSE((Surface{3000, 800, 2}.floor(0) != 3000 || Surface{800, 800, 5}.floor(0) != 4000))
        << "case 2";
    ASSERT_FALSE((Surface{1250, {}, 10}.floor(0) != 1250 || detail::horizon(40000000) < 40000000))
        << "case 3";
    ASSERT_FALSE((drawable_coordinate(125, 500, 1000) != 250 ||
                  drawable_coordinate(-10, 400, 600) != -15 || panel_row(0, 44, 100, 4, 44) != 1 ||
                  panel_row(100, 44, 100, 4, 44) || panel_row(10, 176, 100, 4, 44) ||
                  panel_row(-1, 0, 100, 4, 44)))
        << "case 4";
    ASSERT_FALSE((Surface::lift(1200, 900, 30) != 330 || Surface::lift(1200, 1600, 30) != 0))
        << "case 7";
}

/// Fixture for viewer layer action regression tests.
class LayerActionsTest : public testing::Test {
  protected:
    /// Renderer mock used to verify layer actions.
    Renderer renderer;
};

TEST_F(LayerActionsTest, AppliesExaggeration) {
    const auto actions = layer_actions(renderer, 4);
    ASSERT_EQ(actions.size(), 5u);
    ASSERT_TRUE(apply_layer_action(renderer, actions[2]));
    EXPECT_EQ(renderer.scale, 5);
}

TEST_F(LayerActionsTest, RepeatedActionTogglesOnce) {
    const auto actions = layer_actions(renderer, 4);
    ASSERT_EQ(actions.size(), 5u);
    EXPECT_CALL(renderer, toggle_native_layer(7)).WillOnce([this](unsigned) {
        renderer.enabled = !renderer.enabled;
        return true;
    });
    ASSERT_TRUE(apply_layer_action(renderer, actions.back()));
    EXPECT_FALSE(renderer.enabled);
    ASSERT_TRUE(apply_layer_action(renderer, actions.back()));
    EXPECT_TRUE(layer_actions(renderer, 4).back().visible);
}
