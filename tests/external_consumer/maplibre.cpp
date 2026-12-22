#include "lifecycle.hpp"

int main() {
    unsigned images = 0;
    auto renderer = earthforge::make_maplibre(
        [](std::string_view) {},
        [&images](earthforge::Viewport viewport, std::span<const unsigned char> pixels) {
            if (pixels.size() == static_cast<std::size_t>(viewport.width_px) *
                                     viewport.height_px * 4)
                ++images;
        });
    if (!renderer) return 1;
    const int result = exercise_renderer(*renderer);
    renderer.reset();
    std::cout << "Received images: " << images << '\n';
    return result != 0 ? result : images == 2 ? 0 : 8;
}
