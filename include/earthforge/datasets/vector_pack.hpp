#pragma once
#include "earthforge/interfaces/vector_tile_provider_if.hpp"
#include <filesystem>

namespace earthforge {
/** @brief Optional cumulative profiling for one serialized provider. Read after loading. */
struct VectorTiming {
    double inflate_s = 0;  ///< Gzip expansion in seconds.
    double geometry_s = 0; ///< Command decoding and clipping in seconds.
    double convert_s = 0;  ///< Geographic conversion in seconds.
};

/** @brief Select diagnostics without changing normal viewer behavior. */
struct VectorOptions {
    std::shared_ptr<VectorTiming> timing; ///< Optional counters shared with the calling thread.
    bool points = false;                  ///< Emit POIs as queryable custom points.
    bool reference = false;               ///< Require the optional GDAL decoder.
};

/** @brief Open a trusted read-only MVT MBTiles archive using native decoding.
 * @param archive Existing immutable file. @param dataset_id Stable namespace.
 * @param revision Caller-provided deployment checksum. @param attribution Required display credit.
 * @param corridors_only Keep only motorway and trunk fragments.
 * @param political Include vector boundary fragments alongside roads and buildings.
 * @param options Optional profiling or reference selection.
 * @return Exclusive source suitable for FeatureRepository.
 */
std::unique_ptr<VectorTileProviderIf>
open_vector_pack(const std::filesystem::path& archive, std::string dataset_id, std::string revision,
                 std::string attribution, bool corridors_only = false, bool political = true,
                 VectorOptions options = {});

/** @brief Fill missing zoom 2 and 3 motorway tiles from zoom 4 coverage.
 * @param source Immutable national corridor source with a content-specific revision.
 * @param cache Optional dedicated directory outside the map pack. Empty disables persistence.
 * @return Provider retaining the original attribution and derived fragment provenance.
 */
std::unique_ptr<VectorTileProviderIf>
generalized_corridors(std::unique_ptr<VectorTileProviderIf> source,
                      std::filesystem::path cache = {});
} // namespace earthforge
