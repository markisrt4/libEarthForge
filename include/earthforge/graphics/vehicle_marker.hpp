#pragma once
#include <array>
#include <cstdint>

namespace earthforge {
/** @brief Width and height of the double-resolution ORC chevron in pixels. */
inline constexpr unsigned vehicle_icon_size_px = 64;
/** @brief Top-down, premultiplied RGBA8 pixels, with the tip pointing up. */
using VehiclePixels = std::array<std::uint8_t, vehicle_icon_size_px * vehicle_icon_size_px * 4>;
/** @brief Obtain the shared supersampled vehicle marker.
 * @return Immutable pixel storage valid for the program lifetime.
 */
const VehiclePixels& vehicle_pixels();
} // namespace earthforge
