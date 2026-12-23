#pragma once
#include "earthforge/interfaces/boundary_snapshot.hpp"

namespace earthforge {
/** @brief Backend-independent source of political boundary geometry. */
class BoundaryProviderIf {
  public:
    /** @brief Release provider resources. */
    virtual ~BoundaryProviderIf();
    /** @brief Load an attributed snapshot. @return Boundary data in SI radians. */
    virtual BoundarySnapshot load() = 0;
};
} // namespace earthforge
