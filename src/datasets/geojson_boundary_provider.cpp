// Adapted from OpenRoadCode state_boundary_overlay.py (see docs/OpenRoadCode-LICENSE).
#include "earthforge/datasets/geojson_boundary_provider.hpp"
#include "earthforge/layers/boundary_geometry_builder.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include <nlohmann/json.hpp>
#include <numbers>
#include <set>
#include <stdexcept>
#include <utility>

namespace earthforge {
namespace {
using Json = nlohmann::json;

const Json& nonempty_array(const Json& value) {
    if (!value.is_array() || value.empty())
        throw std::invalid_argument("Expected non-empty boundary array");
    return value;
}

void visit_features(const std::string& text, const auto& visit) {
    const auto root = Json::parse(text);
    if (root.at("type") != "FeatureCollection")
        throw std::invalid_argument("Expected boundary FeatureCollection");
    if (root.contains("crs") &&
        root.at("crs").at("properties").at("name") != "urn:ogc:def:crs:OGC:1.3:CRS84")
        throw std::invalid_argument("Expected WGS84 longitude-first coordinates");
    for (const auto& feature : nonempty_array(root.at("features"))) {
        if (feature.at("type") != "Feature")
            throw std::invalid_argument("Expected boundary Feature");
        const auto& geometry = feature.at("geometry");
        visit(feature, geometry.at("type").get<std::string>(),
              nonempty_array(geometry.at("coordinates")));
    }
}

Polyline read_path(const Json& coordinates) {
    constexpr double radians_per_degree = std::numbers::pi / 180.0;
    Polyline result;
    for (const auto& position : nonempty_array(coordinates)) {
        if (!position.is_array() || position.size() < 2 ||
            !position[0].is_number() || !position[1].is_number())
            throw std::invalid_argument("Expected numeric longitude and latitude");
        GeographicPoint point{position[0].get<double>() * radians_per_degree,
                              position[1].get<double>() * radians_per_degree};
        if (!valid_point(point)) throw std::invalid_argument("Invalid boundary position");
        result.push_back(point);
    }
    return result;
}

void read_lines(const std::string& text, BoundaryRegion& regular,
                BoundaryRegion* disputed = nullptr) {
    visit_features(text, [&](const Json& feature, const std::string& type, const Json& coords) {
        auto* target = &regular;
        if (disputed && (!feature.contains("properties") ||
            !feature.at("properties").contains("FEATURECLA") ||
            feature.at("properties").at("FEATURECLA") != "International boundary (verify)"))
            target = disputed;
        if (type == "LineString") {
            target->paths.push_back(read_path(coords));
        } else if (type == "MultiLineString") {
            for (const auto& line : coords) target->paths.push_back(read_path(line));
        } else {
            throw std::invalid_argument("Expected boundary line geometry");
        }
    });
}

void append_states(const BoundaryDocuments& documents, BoundarySnapshot& snapshot) {
    std::set<std::string> missing{
        "01","02","04","05","06","08","09","10","12","13","15","16","17",
        "18","19","20","21","22","23","24","25","26","27","28","29","30",
        "31","32","33","34","35","36","37","38","39","40","41","42","44",
        "45","46","47","48","49","50","51","53","54","55","56"
    };
    std::vector<BoundaryRings> states;
    std::vector<Polyline> outline;
    visit_features(documents.states, [&](const Json& feature, const std::string& type,
                                         const Json& coords) {
        const auto id = feature.at("properties").at("GEOID").get<std::string>();
        if (!missing.erase(id)) throw std::invalid_argument("Duplicate or unknown state GEOID");
        auto& rings = states.emplace_back();
        auto polygon = [&](const Json& polygon_coords) {
            for (const auto& ring : nonempty_array(polygon_coords))
                rings.push_back(read_path(ring));
        };
        if (type == "Polygon") polygon(coords);
        else if (type == "MultiPolygon") {
            for (const auto& part : coords) polygon(part);
        } else {
            throw std::invalid_argument("Expected state polygon geometry");
        }
        if (documents.emphasis && documents.emphasis->geoid == id)
            outline = build_boundary_paths({rings}, BoundaryEdges::all);
    });
    if (!missing.empty()) throw std::invalid_argument("Incomplete state collection");
    snapshot.regions.push_back({"United States state boundaries", BoundaryKind::state, false,
                                build_boundary_paths(states, BoundaryEdges::shared)});
    if (documents.emphasis)
        snapshot.regions.push_back({documents.emphasis->name, BoundaryKind::state, true,
                                    std::move(outline)});
}
}

GeoJsonBoundaryProvider::GeoJsonBoundaryProvider(BoundaryDocuments documents)
    : documents_(std::move(documents)) {}

BoundarySnapshot GeoJsonBoundaryProvider::load() {
    BoundarySnapshot result{{}, documents_.attribution};
    BoundaryRegion countries{"International boundaries", BoundaryKind::country, false, {}};
    BoundaryRegion disputed{"Disputed or indefinite boundaries", BoundaryKind::disputed, false, {}};
    BoundaryRegion provinces{"Canadian province and territory boundaries", BoundaryKind::state, false, {}};
    try {
        read_lines(documents_.countries, countries, &disputed);
        result.regions.push_back(std::move(countries));
        result.regions.push_back(std::move(disputed));
        append_states(documents_, result);
        read_lines(documents_.provinces, provinces);
        result.regions.push_back(std::move(provinces));
    } catch (const Json::exception& error) {
        throw std::invalid_argument("Invalid boundary JSON (error " + std::to_string(error.id) + ")");
    }
    validate_boundary_snapshot(result);
    return result;
}
}
