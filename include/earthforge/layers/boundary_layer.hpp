#pragma once
#include "earthforge/interfaces/boundary_provider_if.hpp"
namespace earthforge {
/** @brief Validated common boundary presentation state. */
class BoundaryLayer {
public:
    /** @brief Replace snapshot after validation. @param snapshot Attributed SI geometry. */
    void replace(BoundarySnapshot snapshot);
    /** @brief Access current snapshot. @return Reference valid until replacement or destruction. */
    const BoundarySnapshot& snapshot() const noexcept;
private:
    BoundarySnapshot snapshot_;
};
}
