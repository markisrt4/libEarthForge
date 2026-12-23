#include "lifecycle.hpp"
#include <earthforge/backends/asset_renderer.hpp>

int main(int argc, char** argv) {
    earthforge::AssetRendererOptions options;
    if (argc > 1)
        options.root = argv[1];
    options.initial_view = {
        {-83.0 * std::numbers::pi / 180.0, 42.5 * std::numbers::pi / 180.0}, 8.0, 0.0, 0.0};
    auto credit = [](std::string_view) {};
    auto renderer = argc > 1 ? earthforge::make_globe_assets(options, credit)
                             : earthforge::make_osgearth(credit);
    if (!renderer)
        return 1;
    const int result = exercise_renderer(*renderer);
    renderer.reset();
    return result;
}
