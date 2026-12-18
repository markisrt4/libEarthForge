#pragma once
#include "earthforge/datasets/catalog.hpp"
#include "earthforge/geography/features.hpp"
#include "earthforge/interfaces/boundary_provider_if.hpp"
#include <optional>

namespace earthforge {
/** @brief Census state selected for an additional complete outline. */
struct StateEmphasis {
    std::string geoid; ///< Two-character Census state identifier.
    std::string name;  ///< Display name for the outline.
};

/** @brief Owned UTF-8 GeoJSON collections in the OpenRoadCode boundary schema. */
struct BoundaryDocuments {
    std::string states;                    ///< Census FeatureCollection of state polygons.
    std::string countries;                 ///< World line features classified by FEATURECLA.
    std::string provinces;                 ///< Canadian line features.
    std::string attribution;               ///< Complete source credits for display.
    std::optional<StateEmphasis> emphasis; ///< Additional state outline if requested.
};

/** @brief Read local boundary files and combine their unique attribution in input order.
 * @param catalog Trusted offline dataset index.
 * @param states Census polygon dataset ID.
 * @param countries Country line dataset ID.
 * @param provinces Canadian line dataset ID.
 * @param emphasis Optional state outline.
 * @return Owned documents independent of the catalog.
 * @throws std::out_of_range Missing ID.
 * @throws std::invalid_argument Incorrect dataset kind.
 * @throws std::runtime_error Unreadable or empty asset.
 */
BoundaryDocuments read_boundary_documents(const Catalog& catalog, const std::string& states,
                                          const std::string& countries,
                                          const std::string& provinces,
                                          std::optional<StateEmphasis> emphasis = std::nullopt);

/** @brief Preserve state polygons, holes and original tags for jurisdiction queries.
 * @param documents Source Census collection and credits. @return Query-only polygon lease.
 */
FeatureLease retain_states(const BoundaryDocuments& documents);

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
} // namespace earthforge
