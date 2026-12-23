#pragma once
#include "earthforge/geography/feature_model.hpp"
#include <stop_token>

namespace earthforge {
/** @brief Offline vector source. One repository serializes calls on its worker. */
class VectorTileProviderIf {
  public:
    /** @brief Release the provider after all loads complete. */
    virtual ~VectorTileProviderIf() = default;
    /** @brief Identify immutable source contents and decoder policy.
     * @return Dataset revision or checksum namespace for the next request.
     */
    virtual std::string revision() const = 0;
    /** @brief Decode an attributed XYZ tile.
     * @param key North-origin tile. @param stop Cooperative cancellation.
     * @return Null for unavailable coverage or cancellation. Throws on I/O or invalid content.
     */
    virtual std::optional<FeatureTile> load(TileKey key, std::stop_token stop) = 0;
};
} // namespace earthforge
