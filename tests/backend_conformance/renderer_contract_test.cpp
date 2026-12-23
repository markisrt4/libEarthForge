#include "earthforge/geography/feature_model.hpp"
#include "earthforge/interfaces/renderer_if.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include <gtest/gtest.h>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace earthforge;

namespace {
/** @brief Records submissions without a graphics context. */
class FakeRenderer final : public RendererIf, public CameraIf {
  public:
    /** @brief Construct the recording backend. @param enabled Enable the camera and drawing. */
    explicit FakeRenderer(bool enabled) : enabled_(enabled) {}

    RendererCapabilities capabilities() const noexcept override {
        return {.styled_boundaries = enabled_,
                .offscreen = true,
                .headless = true,
                .overlay_primitives = enabled_,
                .geography = enabled_};
    }
    StyleSupport style_support(MapFeature feature) const noexcept override {
        return geographic_support(feature);
    }
    CameraIf* camera() noexcept override { return enabled_ ? this : nullptr; }
    CameraLimits limits() const noexcept override { return {0, 20, 1.48, 1.1}; }
    MapCamera view() const override { return current_; }

    std::size_t boundary_slot = 0;      ///< Number of preceding overlay primitives.
    unsigned frames = 0;                ///< Total submissions.
    std::size_t primitive_count = 0;    ///< Overlay primitives submitted.
    Viewport size{};                    ///< Last submitted viewport.
    std::string credit;                 ///< Captured attribution.
    std::vector<BoundaryStyle> strokes; ///< Recorded styles.

  private:
    bool apply_view(const MapCamera& request) override {
        current_ = request;
        return true;
    }
    bool submit_frame(Viewport viewport, const BoundarySnapshot* snapshot,
                      std::span<const OverlayPrimitive> primitives,
                      std::size_t boundary_index) override {
        ++frames;
        boundary_slot = boundary_index;
        primitive_count = primitives.size();
        size = viewport;
        strokes.clear();
        credit.clear();
        if (snapshot) {
            credit = snapshot->attribution;
            for (const auto& region : snapshot->regions)
                for (std::size_t i = 0; i < region.paths.size(); ++i)
                    strokes.push_back(boundary_style(region.kind, region.emphasized));
        }
        return true;
    }
    bool enabled_;
    MapCamera current_{};
};

bool invalid(const auto& operation) {
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

bool camera_contract(CameraIf& camera) {
    constexpr double pi = std::numbers::pi;
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr double inf = std::numeric_limits<double>::infinity();
    const MapCamera pose{{-1, 0.5}, 14, -pi / 4, pi / 6};
    if (!camera.set_view(pose) || camera.view() != pose)
        return false;
    for (const MapCamera bad :
         {MapCamera{{pi + 1, 0}, 0, 0, 0}, MapCamera{{0, -pi}, 0, 0, 0},
          MapCamera{{nan, 0}, 0, 0, 0}, MapCamera{{}, inf, 0, 0}, MapCamera{{}, 0, nan, 0},
          MapCamera{{}, 0, 0, inf}, MapCamera{{}, 0, 0, -0.1}, MapCamera{{}, 0, 0, pi}}) {
        if (!invalid([&] { camera.set_view(bad); }) || camera.view() != pose)
            return false;
    }
    return true;
}
} // namespace

TEST(RendererContract, CapabilitiesAndFrameSubmission) {
    FakeRenderer backend(true);
    RendererIf& renderer = backend;
    auto* camera = renderer.camera();
    ASSERT_FALSE((!camera || !camera_contract(*camera))) << "case 1";
    const auto before = camera->view();
    ASSERT_FALSE((camera->set_view({{}, 21, 0, 0}) || camera->view() != before)) << "case 2";
    ASSERT_FALSE((!invalid([&] { renderer.render({0, 720}); }) ||
                  !invalid([&] { renderer.render({1280, 0}); }) || backend.frames))
        << "case 3";

    const auto limits = camera->limits();
    ASSERT_FALSE((limits.maximum_zoom_level != 20 || camera->set_view({{0, 1.49}, 8, 0, 0}) ||
                  camera->set_view({{}, 8, 0, 1.2}) || camera->view() != before))
        << "case 12";
    constexpr Viewport size{1280, 720};
    BoundaryLayer layer;
    layer.replace({{{"Outline", BoundaryKind::state, true, {{{0, 0}, {1, 1}}}}}, "Credit"});
    FakeRenderer limited(false);
    auto shared = std::make_shared<const Geography>(
        std::vector<FeatureLease>{retain_boundaries(layer.snapshot())});
    FakeRenderer other(true);
    ASSERT_FALSE(
        (limited.set_geography(shared) || !other.set_geography(shared) ||
         !backend.set_geography(shared) || !other.style_support(MapFeature::boundaries).width ||
         !backend.set_geography(nullptr) || backend.style_support(MapFeature::boundaries).color ||
         !other.style_support(MapFeature::boundaries).color))
        << "case 92";
    Theme unsupported;
    unsupported.set(MapFeature::terrain, {.opacity = 0.2});
    ASSERT_FALSE((limited.set_theme(unsupported) || !limited.set_theme({}))) << "case 90";
    Entities inventory;
    Entity report;
    report.id = "test";
    inventory.update({&report, 1});
    ASSERT_FALSE((limited.render_entities({128, 128}, inventory))) << "case 91";
    ASSERT_FALSE((limited.camera() || limited.render(size, &layer) || limited.frames)) << "case 4";
    ASSERT_FALSE((!limited.render(size) || limited.frames != 1)) << "case 5";
    ASSERT_FALSE((!renderer.render(size, &layer) || backend.frames != 1 ||
                  backend.size.width_px != 1280 || backend.size.height_px != 720 ||
                  backend.credit != "Credit" || backend.strokes.size() != 1 ||
                  backend.strokes.front() != boundary_style(BoundaryKind::state, true)))
        << "case 6";
    BoundaryLayer empty;
    ASSERT_FALSE((!renderer.render(size, &empty) || !backend.credit.empty() ||
                  !backend.strokes.empty() || camera->view() != before))
        << "case 7";
    ASSERT_FALSE((!renderer.render(size, &layer) || !renderer.render(size) ||
                  !backend.credit.empty() || !backend.strokes.empty()))
        << "case 8";
    Overlays overlays;
    OverlaySnapshot scene;
    scene.route.points = {{0, 0}, {1, 1}};
    scene.vehicle = VehicleFrame{{0, 0}, 0.0};
    overlays.replace(scene);
    ASSERT_FALSE((limited.render(size, nullptr, &overlays) || limited.frames != 1)) << "case 9";
    ASSERT_FALSE((!renderer.render(size, &layer, &overlays) || backend.primitive_count != 3))
        << "case 10";
    ASSERT_FALSE((!renderer.render(size) || backend.primitive_count)) << "case 11";
    LayerLayout layout;
    layout.reorder({Layer::route, Layer::boundaries, Layer::vehicle, Layer::aircraft, Layer::pois});
    ASSERT_FALSE((!renderer.render(size, &layer, &overlays, layout) || backend.boundary_slot != 2))
        << "case 13";
    const auto stats = renderer.statistics();
    ASSERT_FALSE((stats.health != RenderHealth::submitted || stats.vertices != 7 ||
                  stats.geometry_bytes != 7 * sizeof(GeographicPoint) || stats.failed != 2 ||
                  stats.submitted != backend.frames || limited.statistics().rejected != 3 ||
                  stats.longest_frame_s < stats.last_frame_s))
        << "case 14";
    layout.show(Layer::boundaries, false);
    ASSERT_FALSE((!renderer.render(size, &layer, &overlays, layout) || !backend.credit.empty()))
        << "case 15";
    scene.route.points = {{3, 0}, {-3, 0}};
    overlays.replace(scene);
    for (int repeat = 0; repeat < 2; ++repeat) {
        ASSERT_FALSE((!renderer.render(size, nullptr, &overlays) || backend.primitive_count != 5 ||
                      renderer.statistics().vertices != 9))
            << "case 16";
    }
    scene.route.points = {{0, 0}, {1, 0}};
    overlays.replace(scene);
    ASSERT_FALSE((!renderer.render(size, nullptr, &overlays) || backend.primitive_count != 3 ||
                  renderer.statistics().vertices != 5))
        << "case 17";
    ASSERT_FALSE(
        (ground_metres_per_pixel({{}, 1, 0, 0}) != ground_metres_per_pixel({{}, 0, 0, 0}) / 2))
        << "case 18";
}
