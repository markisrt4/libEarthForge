// Adapted from OpenRoadCode state_boundary_overlay.py (see docs/OpenRoadCode-LICENSE).
#include "earthforge/datasets/geojson_boundary_provider.hpp"
#include "earthforge/layers/boundary_geometry_builder.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include "earthforge/datasets/geojson_coordinates.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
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
    geojson::check_crs(root);
    for (const auto& feature : nonempty_array(root.at("features"))) {
        if (feature.at("type") != "Feature")
            throw std::invalid_argument("Expected boundary Feature");
        const auto& geometry = feature.at("geometry");
        visit(feature, geometry.at("type").get<std::string>(),
              nonempty_array(geometry.at("coordinates")));
    }
}

void read_lines(const std::string& text, BoundaryRegion& regular,
                BoundaryRegion* disputed = nullptr) {
    visit_features(text, [&](const Json& feature, const std::string& type, const Json& coords) {
        auto* target = &regular;
        if (disputed &&
            (!feature.contains("properties") || !feature.at("properties").contains("FEATURECLA") ||
             feature.at("properties").at("FEATURECLA") != "International boundary (verify)"))
            target = disputed;
        if (type == "LineString") {
            target->paths.push_back(geojson::read_path(coords));
        } else if (type == "MultiLineString") {
            for (const auto& line : coords)
                target->paths.push_back(geojson::read_path(line));
        } else {
            throw std::invalid_argument("Expected boundary line geometry");
        }
    });
}

void append_states(const BoundaryDocuments& documents, BoundarySnapshot& snapshot) {
    std::set<std::string> missing{"01", "02", "04", "05", "06", "08", "09", "10", "12", "13",
                                  "15", "16", "17", "18", "19", "20", "21", "22", "23", "24",
                                  "25", "26", "27", "28", "29", "30", "31", "32", "33", "34",
                                  "35", "36", "37", "38", "39", "40", "41", "42", "44", "45",
                                  "46", "47", "48", "49", "50", "51", "53", "54", "55", "56"};
    std::vector<BoundaryRings> states;
    std::vector<Polyline> outline;
    visit_features(documents.states,
                   [&](const Json& feature, const std::string& type, const Json& coords) {
                       const auto id = feature.at("properties").at("GEOID").get<std::string>();
                       if (!missing.erase(id))
                           throw std::invalid_argument("Duplicate or unknown state GEOID");
                       auto& rings = states.emplace_back();
                       auto polygon = [&](const Json& polygon_coords) {
                           for (const auto& ring : nonempty_array(polygon_coords))
                               rings.push_back(geojson::read_path(ring));
                       };
                       if (type == "Polygon")
                           polygon(coords);
                       else if (type == "MultiPolygon") {
                           for (const auto& part : coords)
                               polygon(part);
                       } else {
                           throw std::invalid_argument("Expected state polygon geometry");
                       }
                       if (documents.emphasis && documents.emphasis->geoid == id)
                           outline = build_boundary_paths({rings}, BoundaryEdges::all);
                   });
    if (!missing.empty())
        throw std::invalid_argument("Incomplete state collection");
    snapshot.regions.push_back({"United States state boundaries", BoundaryKind::state, false,
                                build_boundary_paths(states, BoundaryEdges::shared)});
    if (documents.emphasis)
        snapshot.regions.push_back(
            {documents.emphasis->name, BoundaryKind::state, true, std::move(outline)});
}
} // namespace

FeatureLease retain_states(const BoundaryDocuments& documents) {
    constexpr auto pi = std::numbers::pi;
    FeatureTile tile{"states", documents.attribution, {{-pi, -pi / 2}, {pi, pi / 2}}, {}};
    visit_features(
        documents.states, [&](const Json& feature, const std::string& type, const Json& coords) {
            const auto& tags = feature.at("properties");
            const auto code = tags.at("GEOID").get<std::string>();
            unsigned part = 0;
            auto polygon = [&](const Json& rings) {
                GeographicFeature f;
                f.id = code + "/" + std::to_string(part++);
                f.name = tags.value("NAME", code);
                for (const auto& [key, value] : tags.items())
                    f.attributes[key] = value.is_string() ? value.get<std::string>() : value.dump();
                PoliticalFeature p;
                p.kind = BoundaryKind::state;
                p.area = true;
                f.data = std::move(p);
                for (const auto& ring : nonempty_array(rings))
                    f.paths.push_back(geojson::read_path(ring));
                tile.content.push_back(std::move(f));
            };
            if (type == "Polygon")
                polygon(coords);
            else if (type == "MultiPolygon")
                for (const auto& rings : coords)
                    polygon(rings);
            else
                throw std::invalid_argument("Expected jurisdiction polygons");
        });
    return retain(std::move(tile));
}

BoundaryDocuments read_boundary_documents(const Catalog& catalog, const std::string& states,
                                          const std::string& countries,
                                          const std::string& provinces,
                                          std::optional<StateEmphasis> emphasis) {
    std::set<std::string> seen;
    std::string credit;
    auto read = [&](const std::string& id) {
        const auto& file = catalog.at(id);
        if (file.kind != DatasetKind::boundaries)
            throw std::invalid_argument("Expected a boundary dataset");
        std::ifstream input(file.path, std::ios::binary);
        std::ostringstream content;
        if (!input || !(content << input.rdbuf()) || input.bad())
            throw std::runtime_error("Unable to read boundary dataset");
        if (seen.insert(file.attribution).second) {
            if (!credit.empty())
                credit += " · ";
            credit += file.attribution;
        }
        return content.str();
    };
    return {read(states), read(countries), read(provinces), std::move(credit), std::move(emphasis)};
}

GeoJsonBoundaryProvider::GeoJsonBoundaryProvider(BoundaryDocuments documents)
    : documents_(std::move(documents)) {}

BoundarySnapshot GeoJsonBoundaryProvider::load() {
    BoundarySnapshot result{{}, documents_.attribution};
    BoundaryRegion countries{"International boundaries", BoundaryKind::country, false, {}};
    BoundaryRegion disputed{"Disputed or indefinite boundaries", BoundaryKind::disputed, false, {}};
    BoundaryRegion provinces{
        "Canadian province and territory boundaries", BoundaryKind::state, false, {}};
    try {
        read_lines(documents_.countries, countries, &disputed);
        result.regions.push_back(std::move(countries));
        result.regions.push_back(std::move(disputed));
        append_states(documents_, result);
        read_lines(documents_.provinces, provinces);
        result.regions.push_back(std::move(provinces));
    } catch (const Json::exception& error) {
        throw std::invalid_argument("Invalid boundary JSON (error " + std::to_string(error.id) +
                                    ")");
    }
    validate_boundary_snapshot(result);
    return result;
}
} // namespace earthforge
