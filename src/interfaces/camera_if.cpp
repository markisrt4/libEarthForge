#include "earthforge/interfaces/camera_if.hpp"
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace earthforge {
CameraIf::~CameraIf() = default;

bool CameraIf::set_view(const MapCamera& view) {
    if (!valid_point(view.center) || !std::isfinite(view.zoom_level) ||
        !std::isfinite(view.bearing_rad) || !std::isfinite(view.pitch_rad) ||
        view.pitch_rad < 0 || view.pitch_rad > std::numbers::pi / 2)
        throw std::invalid_argument("Invalid map camera pose");
    return apply_view(view);
}
}
