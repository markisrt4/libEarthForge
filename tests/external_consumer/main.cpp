#include <earthforge/datasets/catalog.hpp>
#include <earthforge/geometry/antimeridian.hpp>
#include <numbers>
int main() {
    const earthforge::Polyline line{{3.0, 0.0}, {-3.0, 0.0}};
    const auto pieces = earthforge::split_antimeridian(line);
    if (pieces.size() != 2)
        return 1;
    if (!earthforge::valid_point({0.0, 0.0}))
        return 2;
    const earthforge::Catalog catalog(".", {});
    return catalog.preferred(earthforge::DatasetKind::imagery) ? 3 : 0;
}
