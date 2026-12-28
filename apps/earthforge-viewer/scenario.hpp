#pragma once
#include "earthforge/scene/overlays.hpp"
#include <istream>

namespace earthforge {
/** @brief One fixed-rate recorded display sample, with angles in radians. */
struct RecordedFrame {
    VehicleFrame vehicle; ///< Ground position and heading.
    Aircraft plane;       ///< WGS84 position, ellipsoid altitude and attitude.
};
/** @brief Read ordered 60 Hz samples in the viewer text format.
 * @param input Borrowed stream of whitespace-separated SI values.
 * @return Validated frames with a stable aircraft identity.
 * @throws std::invalid_argument Empty or malformed recording.
 */
std::vector<RecordedFrame> read_scenario(std::istream& input);
/** @brief Generate a closed 60-second local synthetic recording. */
std::vector<RecordedFrame> relative_scenario(GeographicPoint origin);
} // namespace earthforge
