#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <string>
namespace earthforge {
/** @brief Semantic boundary category. */
enum class BoundaryKind { country, state, disputed };
/** @brief Named boundary geometry in WGS84 radians. */
struct BoundaryRegion {
    std::string name;            ///< Display label.
    BoundaryKind kind;           ///< Political classification used for style resolution.
    bool emphasized;             ///< Draw with highlighted color and width.
    std::vector<Polyline> paths; ///< WGS84 longitude-first lines in radians.
};
/** @brief Attributed boundary snapshot. */
struct BoundarySnapshot {
    std::vector<BoundaryRegion> regions; ///< Ordered drawing groups.
    std::string attribution;             ///< Credit displayed with these groups.
};
/** @brief Backend-independent source of political boundary geometry. */
class BoundaryProviderIf {
  public:
    /** @brief Release provider resources. */
    virtual ~BoundaryProviderIf();
    /** @brief Load an attributed snapshot. @return Boundary data in SI radians. */
    virtual BoundarySnapshot load() = 0;
};
} // namespace earthforge
