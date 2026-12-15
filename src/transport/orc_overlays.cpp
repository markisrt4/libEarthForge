// ORC aircraft_overlay.py and route_geojson_mapper.py, docs/OpenRoadCode-LICENSE.
#include "earthforge/transport/orc_presentation.hpp"
#include "../datasets/geojson_coordinates.hpp"
#include <map>
#include <utility>

namespace earthforge {
namespace {
using Json = nlohmann::json;

Aircraft read_aircraft(const Json& props, const Json& coords) {
    Aircraft plane{};
    plane.position = detail::read_point(coords);
    plane.icao = props.at("icao").get<std::string>();
    if (plane.icao.size() != 6) throw std::invalid_argument("Invalid aircraft identity");
    plane.callsign = props.value("callsign", "");
    plane.selected = props.value("selected", false);
    const auto kind = props.value("aircraft_kind", "");
    if (kind == "light") plane.kind = AircraftKind::light;
    if (kind == "rotor") plane.kind = AircraftKind::rotor;
    if (props.contains("altitude_ft")) {
        const auto& altitude = props.at("altitude_ft");
        if (!altitude.is_number()) throw std::invalid_argument("Invalid aircraft altitude");
        plane.altitude = AircraftAltitude{altitude.get<double>() * 0.3048, AltitudeReference::unknown};
    }
    if (props.contains("heading_deg")) {
        const auto& heading = props.at("heading_deg");
        if (!heading.is_number()) throw std::invalid_argument("Invalid aircraft heading");
        plane.heading_rad = heading.get<double>() * (std::numbers::pi/180);
    }
    return plane;
}
}

bool apply_orc_overlay(std::string_view payload, Overlays& overlays) {
    try {
        const auto command = Json::parse(payload.begin(), payload.end());
        const auto name = command.at("command").get<std::string>();
        const auto& root = command.at("geojson");
        detail::check_crs(root);
        auto next = overlays.snapshot();
        if (name == "set_route") next.route = {};
        else if (name == "set_aircraft") next.aircraft.clear();
        else if (name == "set_poi_results") next.pois.clear();
        else return false;
        std::map<std::string, Polyline> trails;
        auto visit = [&](const Json& feature) {
            if (feature.at("type") != "Feature") throw std::invalid_argument("Expected feature");
            const auto& geometry = feature.at("geometry");
            const auto& type = geometry.at("type");
            const auto& points = geometry.at("coordinates");
            const auto& props = feature.at("properties");
            if (name == "set_route" && type == "LineString" && next.route.points.empty()) {
                next.route.points = detail::read_path(points);
                next.route.off_route = props.value("off_route", false);
                next.route.complete = props.value("route_complete", false);
            } else if (name == "set_poi_results" && type == "Point") {
                next.pois.push_back({props.at("id").get<std::string>(),
                    props.value("label", props.value("name", "Place")),
                    props.value("category", ""), detail::read_point(points)});
            } else if (name == "set_aircraft" && type == "Point") {
                next.aircraft.push_back(read_aircraft(props, points));
            } else if (name == "set_aircraft" && type == "LineString") {
                if (!trails.emplace(props.at("icao").get<std::string>(), detail::read_path(points)).second)
                    throw std::invalid_argument("Duplicate aircraft trail");
            } else {
                throw std::invalid_argument("Unsupported overlay geometry");
            }
        };
        if (root.at("type") == "Feature") visit(root);
        else if (root.at("type") == "FeatureCollection" && root.at("features").is_array()) {
            for (const auto& feature : root.at("features")) visit(feature);
        } else return false;
        for (auto& plane : next.aircraft) {
            if (auto node = trails.extract(plane.icao)) plane.trail = std::move(node.mapped());
        }
        if (!trails.empty()) return false;
        const std::string hovered(overlays.hovered());
        overlays.replace(std::move(next));
        if (name != "set_poi_results" && !hovered.empty()) overlays.hover(hovered);
        return true;
    } catch (const Json::exception&) {
        return false;
    } catch (const std::invalid_argument&) {
        return false;
    }
}
}
