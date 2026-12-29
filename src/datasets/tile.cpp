#include "earthforge/datasets/tile.hpp"
#include <mathforge/geodesy/bounds.hpp>

namespace earthforge {
bool GeographicExtent::contains(GeographicPoint point) const noexcept {
    return mathforge::bounds_contain(
        {southwest.latitude_rad, southwest.longitude_rad,
         northeast.latitude_rad, northeast.longitude_rad},
        {point.latitude_rad, point.longitude_rad});
}
bool GeographicExtent::covers_terrain_sample(const GeographicExtent& mesh) const noexcept {
    const auto [west, south] = mesh.southwest;
    const auto [east, north] = mesh.northeast;
    if (!valid_point(mesh.southwest) || !valid_point(mesh.northeast) || west > east ||
        south > north)
        return false;
    // Longitude and latitude samples form a Cartesian product. Check the pole separately
    // because every longitude represents the same position there.
    bool row = false;
    for (int i = 0; i <= 32; ++i) {
        const double latitude = north - (north - south) * i / 32;
        if (contains({west, latitude}))
            return true;
        row = row || (southwest.latitude_rad <= latitude && latitude <= northeast.latitude_rad);
    }
    if (!row)
        return false;
    const GeographicExtent band{{southwest.longitude_rad, 0}, {northeast.longitude_rad, 0}};
    if (!valid_point(southwest) || !valid_point(northeast))
        return false;
    for (int i = 1; i <= 32; ++i)
        if (band.contains({west + (east - west) * i / 32, 0}))
            return true;
    return false;
}
} // namespace earthforge
