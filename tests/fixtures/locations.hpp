#pragma once
#include "earthforge/datasets/tile.hpp"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace earthforge::fixtures {
struct Location {
    std::string id;
    GeographicPoint point;
    TileKey key;
};

inline std::vector<Location> locations() {
    std::ifstream input(EARTHFORGE_LOCATIONS);
    std::string line;
    if (!std::getline(input, line) || line != "id longitude_rad latitude_rad level x y")
        throw std::runtime_error("Missing or invalid geographic fixture");
    std::vector<Location> result;
    while (std::getline(input, line)) {
        std::istringstream row(line);
        Location site{};
        std::string extra;
        if (!(row >> site.id >> site.point.longitude_rad >> site.point.latitude_rad >>
              site.key.level >> site.key.x >> site.key.y) ||
            row >> extra)
            throw std::runtime_error("Invalid location " + line);
        result.push_back(site);
    }
    if (result.empty())
        throw std::runtime_error("Empty geographic fixture");
    return result;
}
} // namespace earthforge::fixtures
