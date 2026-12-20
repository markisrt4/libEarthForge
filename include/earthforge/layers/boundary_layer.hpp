#pragma once
#include "earthforge/interfaces/boundary_provider_if.hpp"
#include <memory>
namespace earthforge {
/** @brief Check the shared presentation limits without taking ownership.
 * @param snapshot Attributed WGS84 geometry in radians.
 * @throws std::invalid_argument Invalid metadata, geometry or collection size.
 */
void validate_boundary_snapshot(const BoundarySnapshot& snapshot);
/** @brief Validated common boundary presentation state. */
class BoundaryLayer {
  public:
    /** @brief Replace snapshot after validation. @param snapshot Attributed SI geometry. */
    void replace(BoundarySnapshot snapshot);
    /** @brief Access current snapshot. @return Reference valid until replacement or destruction. */
    const BoundarySnapshot& snapshot() const noexcept;

    /** @brief Retain immutable geometry across replacement. @return Owned snapshot or null. */
    std::shared_ptr<const BoundarySnapshot> shared_snapshot() const noexcept { return snapshot_; }

  private:
    std::shared_ptr<const BoundarySnapshot> snapshot_;
};
} // namespace earthforge
