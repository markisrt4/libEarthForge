#pragma once
#include "earthforge/datasets/resource_executor.hpp"
#include <filesystem>

namespace earthforge::detail {
/** @brief Prepared VRT and its owning temporary directory. */
struct PreparedImagery {
    std::filesystem::path directory; ///< Private temporary directory.
    std::filesystem::path vrt;       ///< Georeferenced VRT referencing installed source.
    /** @brief Remove only the owned temporary directory. */
    ~PreparedImagery();
};

/** @brief Prepare a georeferenced VRT without copying raster pixels.
 * @param asset Selected imagery metadata.
 * @param stop Cooperative cancellation token.
 * @return Owned temporary VRT, or null on cancellation.
 * @throws std::exception Invalid source or GDAL preparation failure.
 */
PreparedResource prepare_imagery(const Dataset& asset, std::stop_token stop);
} // namespace earthforge::detail
