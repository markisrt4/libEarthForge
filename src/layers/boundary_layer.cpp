#include "earthforge/layers/boundary_layer.hpp"
#include "earthforge/geometry/antimeridian.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>
namespace earthforge {
namespace {
bool blank(const std::string& value) {
    return value.find_first_not_of(" \t\r\n") == std::string::npos;
}
} // namespace
void validate_boundary_snapshot(const BoundarySnapshot& snapshot) {
    if (blank(snapshot.attribution) || snapshot.attribution.size() > 240 ||
        snapshot.regions.empty() || snapshot.regions.size() > 16)
        throw std::invalid_argument("Invalid boundary snapshot");
    for (const auto& region : snapshot.regions) {
        if (blank(region.name) || region.paths.empty() || region.paths.size() > 512 ||
            (region.kind != BoundaryKind::country && region.kind != BoundaryKind::state &&
             region.kind != BoundaryKind::disputed))
            throw std::invalid_argument("Invalid boundary region");
        std::size_t count = 0;
        for (const auto& path : region.paths) {
            if (path.size() < 2 || path.size() > 20000 - count ||
                !std::all_of(path.begin(), path.end(), valid_point))
                throw std::invalid_argument("Invalid boundary path");
            count += path.size();
        }
    }
}
void BoundaryLayer::replace(BoundarySnapshot snapshot) {
    validate_boundary_snapshot(snapshot);
    for (auto& region : snapshot.regions) {
        std::vector<Polyline> paths;
        for (const auto& path : region.paths)
            for (auto& piece : split_antimeridian(path))
                paths.push_back(std::move(piece));
        region.paths = std::move(paths);
    }
    validate_boundary_snapshot(snapshot);
    snapshot_ = std::make_shared<const BoundarySnapshot>(std::move(snapshot));
}
const BoundarySnapshot& BoundaryLayer::snapshot() const noexcept {
    static const BoundarySnapshot empty;
    return snapshot_ ? *snapshot_ : empty;
}
} // namespace earthforge
