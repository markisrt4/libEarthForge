#include "earthforge/geometry/polyline_geometry.hpp"
#include <cmath>
#include <numbers>
namespace earthforge {
bool valid_point(GeographicPoint point) noexcept {
    return std::isfinite(point.longitude_rad) && std::isfinite(point.latitude_rad) &&
           std::abs(point.longitude_rad) <= std::numbers::pi &&
           std::abs(point.latitude_rad) <= std::numbers::pi / 2;
}
} // namespace earthforge
