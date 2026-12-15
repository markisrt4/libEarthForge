#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <string>
namespace earthforge {
/** @brief Semantic boundary category. */
enum class BoundaryKind { country, state, disputed };
/** @brief Named boundary geometry in WGS84 radians. */
struct BoundaryRegion {
    std::string name;
    BoundaryKind kind;
    bool emphasized;
    std::vector<Polyline> paths;
};
/** @brief Attributed boundary snapshot. */
struct BoundarySnapshot {
    std::vector<BoundaryRegion> regions;
    std::string attribution;
};
/** @brief Backend-independent source of political boundary geometry. */
class BoundaryProviderIf {
public:
    /** @brief Release provider resources. */
    virtual ~BoundaryProviderIf();
    /** @brief Load an attributed snapshot. @return Boundary data in SI radians. */
    virtual BoundarySnapshot load() = 0;
};
}
