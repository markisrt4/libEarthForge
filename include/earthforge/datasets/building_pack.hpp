#pragma once
#include "earthforge/geography/feature_model.hpp"
#include <filesystem>
#include <stop_token>

namespace earthforge {
/** @brief Import one named ORC building tile into a shared geographic snapshot.
 * @param directory Immutable, trusted pack previously validated by earthforge-assets.
 * @param id Stable dataset identity.
 * @param tile_id Identifier from manifest.json. This is an adaptive cell, independent of XYZ.
 * @param stop Cancellation checked before I/O and between features.
 * @return Owned lease with ground-relative heights, or null on cancellation or absent cell.
 * @throws std::exception Invalid pack, geometry, provenance or heights.
 */
FeatureLease load_building_tile(const std::filesystem::path& directory, std::string id,
                                std::string_view tile_id, std::stop_token stop = {});
} // namespace earthforge
