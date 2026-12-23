#pragma once
#include "earthforge/interfaces/vector_tile_provider_if.hpp"
#include <filesystem>

namespace earthforge {
/** @brief Outcome of an individual immutable tile lookup. */
enum class VectorStatus {
    missing,     ///< No TMS row.
    empty,       ///< Empty payload or layer set without source features.
    decoded,     ///< Valid features, possibly filtered by policy.
    cancelled,   ///< Caller stopped the request.
    malformed,   ///< Invalid or excessive payload.
    unsupported, ///< Unsupported encoding or schema version.
    archive      ///< SQLite read failure.
};

/** @brief Last lookup details. Keep local because tile addresses identify locations. */
struct VectorDiagnostic {
    std::string dataset;                         ///< Revision including decoder policy.
    TileKey key{};                               ///< North-origin XYZ.
    VectorStatus status = VectorStatus::missing; ///< Last outcome.
    std::string compression;                     ///< Plain, gzip or unknown.
    std::string reason;                          ///< Local failure description.
};

/** @brief Optional cumulative profiling for one serialized provider. Read after loading. */
struct VectorTiming {
    VectorDiagnostic last; ///< Last attempted tile, including failures.
    double inflate_s = 0;  ///< Gzip expansion in seconds.
    double geometry_s = 0; ///< Command decoding and clipping in seconds.
    double convert_s = 0;  ///< Geographic conversion in seconds.
};

/** @brief Select diagnostics without changing normal viewer behavior. */
struct VectorOptions {
    std::shared_ptr<VectorTiming> timing; ///< Optional counters shared with the calling thread.
    bool points = false;                  ///< Emit POIs as queryable custom points.
    bool reference = false;               ///< Require the optional GDAL decoder.
    /** @brief Include native POIs without changing presentation defaults.
     * @return Options for the existing vector provider.
     */
    static VectorOptions for_queries() { return {{}, true, false}; }
};

/** @brief Read declared MBTiles coverage, in radians, southwest then northeast.
 * @param archive Trusted read-only archive.
 * @return Valid declared bounds, or empty for absent or malformed metadata.
 */
std::optional<std::pair<GeographicPoint, GeographicPoint>>
vector_pack_bounds(const std::filesystem::path& archive);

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
