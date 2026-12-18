#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace earthforge {
/** @brief Offline content category. */
enum class DatasetKind { boundaries, imagery, terrain, buildings, style };
/** @brief One local asset with provenance and relative path under a trusted root. */
struct Dataset {
    std::string id;             ///< Stable catalog identity.
    std::string attribution;    ///< Required dataset display credit.
    DatasetKind kind;           ///< Type of local content.
    std::filesystem::path path; ///< Relative input path, resolved to an absolute path on lookup.
    int priority = 0;           ///< Higher values take precedence.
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
    const Dataset& at(const std::string& id) const { return files_.at(id); }
    /** @brief Select highest priority with lexical ID tie breaking.
     * @param kind Required asset type.
     * @return Borrowed metadata or null if unavailable.
     */
    const Dataset* preferred(DatasetKind kind) const;

  private:
    std::map<std::string, Dataset> files_;
};
} // namespace earthforge
