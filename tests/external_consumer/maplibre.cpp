#include <earthforge/backends/native.hpp>

int main() {
    auto renderer = earthforge::make_maplibre(
        [](std::string_view) {},
        [](earthforge::Viewport, std::span<const unsigned char>) {});
    return renderer ? 0 : 1;
}
