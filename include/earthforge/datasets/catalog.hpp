#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace earthforge {
/** @brief Offline content category. */
enum class DatasetKind { boundaries, imagery, terrain, buildings, style, vector, search };
/** @brief Non-wrapping geographic coverage in degrees. */
struct AssetCoverage {
    double west;  ///< Western longitude.
    double south; ///< Southern latitude.
    double east;  ///< Eastern longitude.
    double north; ///< Northern latitude.
};

/** @brief Selection constraints for a geographic working set. */
struct AssetSelection {
    AssetCoverage visible;      ///< Visible geographic extent.
    double degrees_per_pixel;   ///< Desired angular sampling interval.
    std::uint64_t budget_bytes; ///< Estimated decoded resource budget.
    std::size_t max_assets;     ///< Maximum number of selected resources.
    std::string fallback_id{};  ///< Optional pinned asset from this catalog.
};

/** @brief One local asset with provenance and relative path under a trusted root. */
struct Dataset {
    std::string id;             ///< Stable catalog identity.
    std::string attribution;    ///< Required dataset display credit.
    DatasetKind kind;           ///< Type of local content.
    std::filesystem::path path; ///< Relative input path, resolved to an absolute path on lookup.
    int priority = 0;           ///< Higher values take precedence.
    std::optional<AssetCoverage> coverage{}; ///< Optional spatial metadata.
    double degrees_per_pixel = 0;            ///< Source angular sampling interval, zero if unknown.
    std::uint64_t decoded_bytes = 0;         ///< Estimated resource cost, zero if unknown.
    unsigned overview_pixels = 0; ///< Materialized square overview size, zero for original raster.
    std::string format{};         ///< Manifest format identifier, empty if unknown.
    std::string license{};        ///< Declared usage license, empty if unknown.
    std::optional<std::uint64_t> stored_bytes{}; ///< On-disk artifact size, if known.
    std::string sha256{}; ///< Declared artifact digest, not proof of verification.
};

/** @brief Offline file catalog. The host owns the stable, trusted filesystem tree. */
class Catalog {
  public:
    /** @brief Index regular files, rejecting duplicate IDs and root escapes.
     * @param root Existing dataset directory.
     * @param files Metadata and relative paths.
     * @throws std::invalid_argument Invalid metadata or paths.
     * @throws std::filesystem::filesystem_error File resolution failed.
     */
    Catalog(const std::filesystem::path& root, std::vector<Dataset> files);
    /** @brief Resolve a dataset by ID.
     * @param id Dataset identity.
     * @return Metadata with absolute path valid for the catalog lifetime.
     * @throws std::out_of_range Unknown identity.
     */
    const Dataset& at(const std::string& id) const {
        if (auto it = overviews_.find(id); it != overviews_.end())
            return it->second;
        return files_.at(id);
    }
    /** @brief Select highest priority with lexical ID tie breaking.
     * @param kind Required asset type.
     * @return Borrowed metadata or null if unavailable.
     */
    const Dataset* preferred(DatasetKind kind) const;

    /** @brief Reserve one installed full-world raster outside regional selection.
     * @param budget Maximum decoded bytes for the persistent base layer.
     * @return Owned metadata, or null if no suitable image exists.
     */
    std::optional<Dataset> take_world_image(std::uint64_t budget);

    /** @brief Choose a regional raster or bounded derivative for this view.
     * @param request Visible extent, sampling interval and overview-only limits.
     * @return Catalog-owned metadata or null if no intersecting image fits.
     * @throws std::invalid_argument Invalid view or sampling interval.
     */
    const Dataset* geographic_overview(const AssetSelection& request) const;

    /** @brief Select intersecting assets closest to requested sampling resolution.
     * @param kind Required asset category.
     * @param request Spatial and resource constraints.
     * @return Borrowed metadata in preference order, within estimated budget.
     * @throws std::invalid_argument Invalid selection constraints.
     */
    std::vector<const Dataset*> select(DatasetKind kind, const AssetSelection& request) const;

  private:
    std::map<std::string, Dataset> files_;
    std::map<std::string, Dataset> overviews_; ///< Fallback-only derivatives.
};
} // namespace earthforge
