#pragma once
#include "earthforge/datasets/vector_pack.hpp"
#include <stdexcept>

namespace earthforge::mvt {
/** @brief Recognized wire data outside the implemented MVT profile. */
struct Unsupported : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/** @brief Classify a source row before fragment emission.
 * @param f Destination metadata. @param layer Source layer. @param corridors Major roads only.
 * @return Whether the source is supported.
 */
bool classify(GeographicFeature& f, std::string_view layer, bool corridors);

/** @brief Decode one plain payload into a caller-owned tile.
 * @param bytes Borrowed MVT. @param key XYZ address. @param stop Cancellation.
 * @param corridors Major roads only. @param political Include boundaries.
 * @param points Include POIs. @param tile Destination. @param timing Accumulated stage durations.
 */
void decode(std::string_view bytes, TileKey key, std::stop_token stop, bool corridors,
            bool political, bool points, FeatureTile& tile, VectorTiming& timing);
#ifdef EARTHFORGE_GDAL_REFERENCE
/** @brief Decode plain bytes with the optional OGR oracle.
 * @param bytes Borrowed MVT. @param key XYZ address. @param stop Cancellation.
 * @param corridors_ Major roads only. @param political_ Include boundaries.
 * @param tile Destination.
 */
void reference(std::string_view bytes, TileKey key, std::stop_token stop, bool corridors_,
               bool political_, FeatureTile& tile);
#endif
} // namespace earthforge::mvt
