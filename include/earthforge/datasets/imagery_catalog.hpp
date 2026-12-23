#pragma once
#include "earthforge/datasets/catalog.hpp"

namespace earthforge {
/** @brief Discover published single-image packs without decoding or hashing raster data.
 * @param directory Trusted installed data root or map-pack directory.
 * @return Catalog of spatial imagery metadata and existing source paths.
 * @throws std::exception Invalid published imagery metadata or filesystem failure.
 */
Catalog discover_imagery(const std::filesystem::path& directory);
} // namespace earthforge
