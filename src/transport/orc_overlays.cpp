// ORC aircraft_overlay.py and route_geojson_mapper.py, docs/OpenRoadCode-LICENSE.
#include "earthforge/datasets/geojson_coordinates.hpp"
#include "earthforge/transport/orc_presentation.hpp"
#include <map>
#include <utility>

namespace earthforge {
namespace {
using Json = nlohmann::json;

Aircraft read_aircraft(const Json& props, const Json& coords) {
    Aircraft plane{};
    plane.position = geojson::read_point(coords);
    plane.icao = props.at("icao").get<std::string>();
    if (plane.icao.size() != 6)
        throw std::invalid_argument("Invalid aircraft identity");
    plane.callsign = props.value("callsign", "");
    plane.selected = props.value("selected", false);
    const auto kind = props.value("aircraft_kind", "");
    if (kind == "light")
        plane.kind = AircraftKind::light;
    if (kind == "rotor")
        plane.kind = AircraftKind::rotor;
    if (props.contains("altitude_m") || props.contains("altitude_ft")) {
        const bool metric = props.contains("altitude_m");
        const auto& altitude = props.at(metric ? "altitude_m" : "altitude_ft");
        if ((metric && props.contains("altitude_ft")) || !altitude.is_number())
            throw std::invalid_argument("Ambiguous altitude");
        const auto datum = props.value("altitude_reference", "unknown");
        auto ref = AltitudeReference::unknown;
        if (datum == "ellipsoid")
            ref = AltitudeReference::ellipsoid;
        else if (datum == "mean_sea_level")
            ref = AltitudeReference::mean_sea_level;
        else if (datum == "pressure")
            ref = AltitudeReference::pressure;
        else if (datum != "unknown")
            throw std::invalid_argument("Invalid altitude reference");
        plane.altitude = AircraftAltitude{altitude.get<double>() * (metric ? 1.0 : 0.3048), ref};
    }
    auto angle = [&](std::string key) -> std::optional<double> {
        const auto rad = key + "_rad", deg = key + "_deg";
        if (props.contains(rad) && props.contains(deg))
            throw std::invalid_argument("Ambiguous angle");
        if (!props.contains(rad) && !props.contains(deg))
            return {};
        const auto& value = props.at(props.contains(rad) ? rad : deg);
        if (!value.is_number())
            throw std::invalid_argument("Invalid aircraft attitude");
        return value.get<double>() * (props.contains(rad) ? 1.0 : std::numbers::pi / 180);
    };
    plane.heading_rad = angle("heading");
    plane.pitch_rad = angle("pitch");
    plane.roll_rad = angle("roll");
    plane.course_rad = angle("course");
    return plane;
}
} // namespace

bool apply_orc_overlay(std::string_view payload, Overlays& overlays) {
    try {
        const auto command = Json::parse(payload.begin(), payload.end());
        const auto name = command.at("command").get<std::string>();
        const auto& root = command.at("geojson");
        geojson::check_crs(root);
        if (name != "set_route" && name != "set_aircraft" && name != "set_poi_results")
            return false;
        OverlaySnapshot next;
        std::map<std::string, Polyline> trails;
        auto visit = [&](const Json& feature) {
            if (feature.at("type") != "Feature")
                throw std::invalid_argument("Expected feature");
            const auto& geometry = feature.at("geometry");
            const auto& type = geometry.at("type");
            const auto& points = geometry.at("coordinates");
            const auto& props = feature.at("properties");
            if (name == "set_route" && type == "LineString" && next.route.points.empty()) {
                next.route.points = geojson::read_path(points);
                next.route.off_route = props.value("off_route", false);
                next.route.complete = props.value("route_complete", false);
            } else if (name == "set_poi_results" && type == "Point") {
                next.pois.push_back({props.at("id").get<std::string>(),
                                     props.value("label", props.value("name", "Place")),
                                     props.value("category", ""), geojson::read_point(points)});
            } else if (name == "set_aircraft" && type == "Point") {
                next.aircraft.push_back(read_aircraft(props, points));
            } else if (name == "set_aircraft" && type == "LineString") {
                if (!trails.emplace(props.at("icao").get<std::string>(), geojson::read_path(points))
                         .second)
                    throw std::invalid_argument("Duplicate aircraft trail");
            } else {
                throw std::invalid_argument("Unsupported overlay geometry");
            }
        };
        if (root.at("type") == "Feature")
            visit(root);
        else if (root.at("type") == "FeatureCollection" && root.at("features").is_array()) {
            for (const auto& feature : root.at("features"))
                visit(feature);
        } else
            return false;
        for (auto& plane : next.aircraft) {
            if (auto node = trails.extract(plane.icao))
                plane.trail = std::move(node.mapped());
        }
        if (!trails.empty())
            return false;
        if (name == "set_route")
            overlays.update_route(std::move(next.route));
        else if (name == "set_aircraft")
            overlays.update_aircraft(std::move(next.aircraft));
        else
            overlays.update_pois(std::move(next.pois));
        return true;
    } catch (const Json::exception&) {
        return false;
    } catch (const std::invalid_argument&) {
        return false;
    }
}
} // namespace earthforge
