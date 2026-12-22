#include "lifecycle.hpp"
#include <earthforge/backends/asset_renderer.hpp>
#include <earthforge/layers/boundary_layer.hpp>
#include <cmath>

namespace {
bool preserves_camera_on_reload(earthforge::RendererIf& renderer) {
    using namespace earthforge;
    auto& camera = *renderer.camera();
    const MapCamera pose{{-1.45, 0.74}, 10.5, 0.6, 0.4};
    if (!camera.set_view(pose)) return false;

    // Adding and clearing geometry both rebuild the loaded MapLibre style.
    BoundaryLayer line;
    line.replace({{{"Line", BoundaryKind::state, false, {{{-1.451, 0.74}, {-1.449, 0.74}}}}},
                  "Synthetic boundary"});
    const auto check = [&](const BoundaryLayer* boundaries) {
        if (!renderer.render({640, 360}, boundaries)) return false;
        const auto actual = camera.view();
        constexpr double tolerance = 1e-8;
        return std::abs(actual.center.longitude_rad - pose.center.longitude_rad) < tolerance &&
               std::abs(actual.center.latitude_rad - pose.center.latitude_rad) < tolerance &&
               std::abs(actual.zoom_level - pose.zoom_level) < tolerance &&
               std::abs(actual.bearing_rad - pose.bearing_rad) < tolerance &&
               std::abs(actual.pitch_rad - pose.pitch_rad) < tolerance;
    };
    return check(&line) && check(nullptr);
}
} // namespace

int main(int argc, char** argv) {
    earthforge::AssetRendererOptions options;
    if (argc > 1) options.root = argv[1];
    options.initial_view = {{-83.0 * std::numbers::pi / 180.0, 42.5 * std::numbers::pi / 180.0}, 8.0, 0.0, 0.0};
    unsigned images = 0;
    auto image =
        [&images](earthforge::Viewport viewport, std::span<const unsigned char> pixels) {
            if (pixels.size() == static_cast<std::size_t>(viewport.width_px) *
                                     viewport.height_px * 4)
                ++images;
        };
    auto credit = [](std::string_view) {};
    auto renderer = argc > 1 ? earthforge::make_maplibre_assets(options, credit, image)
                             : earthforge::make_maplibre(credit, image);
    if (!renderer) return 1;
    int result = exercise_renderer(*renderer);
    if (!result && !preserves_camera_on_reload(*renderer)) result = 9;
    renderer.reset();
    std::cout << "Received images: " << images << '\n';
    return result != 0 ? result : images == 4 ? 0 : 8;
}
