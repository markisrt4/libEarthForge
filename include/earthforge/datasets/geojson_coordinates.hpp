#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>

namespace earthforge::geojson {
/** @brief Reject unsupported coordinate systems. @param root GeoJSON document. */
inline void check_crs(const nlohmann::json& root) {
    if (root.contains("crs") &&
        root.at("crs").at("properties").at("name") != "urn:ogc:def:crs:OGC:1.3:CRS84")
        throw std::invalid_argument("Expected WGS84 longitude-first coordinates");
}
/** @brief Decode longitude first. @param position GeoJSON coordinates. @return WGS84 point in
 * radians. */
inline GeographicPoint read_point(const nlohmann::json& position) {
    constexpr double radians_per_degree = std::numbers::pi / 180.0;
    if (!position.is_array() || position.size() < 2 || !position[0].is_number() ||
        !position[1].is_number())
        throw std::invalid_argument("Expected numeric longitude and latitude");
    GeographicPoint point{position[0].get<double>() * radians_per_degree,
                          position[1].get<double>() * radians_per_degree};
    if (!valid_point(point))
        throw std::invalid_argument("Invalid GeoJSON position");
    return point;
}
/** @brief Decode a line. @param coordinates GeoJSON positions. @return Ordered path in radians. */
inline Polyline read_path(const nlohmann::json& coordinates) {
    if (!coordinates.is_array() || coordinates.size() < 2)
        throw std::invalid_argument("Expected a GeoJSON line");
    Polyline result;
    for (const auto& position : coordinates)
        result.push_back(read_point(position));
    return result;
}
} // namespace earthforge::geojson
