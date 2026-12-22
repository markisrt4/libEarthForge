#include <earthforge/backends/native.hpp>
int main() {
    auto renderer = earthforge::make_osgearth([](std::string_view) {});
    return renderer ? 0 : 1;
}
