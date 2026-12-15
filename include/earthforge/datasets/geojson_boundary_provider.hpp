#pragma once
#include "earthforge/interfaces/boundary_provider_if.hpp"
#include <optional>

namespace earthforge {
/** @brief Census state selected for an additional complete outline. */
struct StateEmphasis {
    std::string geoid;
    std::string name;
};

/** @brief Owned UTF-8 GeoJSON collections in the OpenRoadCode boundary schema. */
struct BoundaryDocuments {
    std::string states;
    std::string countries;
    std::string provinces;
    std::string attribution;
    std::optional<StateEmphasis> emphasis;
};

/** @brief Synchronous, read-only adapter for WGS84 longitude-first assets.
 * No file access, background workers or retained caller references.
 */
class GeoJsonBoundaryProvider final : public BoundaryProviderIf {
public:
    /** @brief Take ownership of the input documents.
     * @param documents Reviewed 50-state polygons, world and provincial lines, and credit.
     */
    explicit GeoJsonBoundaryProvider(BoundaryDocuments documents);

    /** @brief Parse all collections and validate the complete presentation.
     * @return Independent snapshot in WGS84 radians, without elevation.
     * @throws std::invalid_argument Invalid JSON, unsupported schema or invalid geometry.
     */
    BoundarySnapshot load() override;
private:
    BoundaryDocuments documents_;
};
}
