#include "lifecycle.hpp"
#include <earthforge/backends/asset_renderer.hpp>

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
    const int result = exercise_renderer(*renderer);
    renderer.reset();
    std::cout << "Received images: " << images << '\n';
    return result != 0 ? result : images == 2 ? 0 : 8;
}
