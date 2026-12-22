#include "lifecycle.hpp"

int main() {
    auto renderer = earthforge::make_osgearth([](std::string_view) {});
    if (!renderer) return 1;
    const int result = exercise_renderer(*renderer);
    renderer.reset();
    return result;
}
