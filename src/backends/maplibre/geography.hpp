#pragma once
#include "earthforge/geometry/antimeridian.hpp"
#include "earthforge/layers/geographic_style.hpp"
#include <cstdio>
#include <mbgl/style/layers/fill_extrusion_layer.hpp>
#include <mbgl/style/sources/geojson_source.hpp>
#include <mbgl/style/style.hpp>
#include <nlohmann/json.hpp>
#include <numbers>

namespace earthforge::detail {
/** @brief Install an empty geographic source and data-driven native layers.
 * @param style Mutable MapLibre style document.
 */
inline void geographic_layers(nlohmann::json& style) {
    using Json = nlohmann::json;
    constexpr auto source = "earthforge-geography";
    style["sources"][source] = {
        {"type", "geojson"},
        {"data", {{"type", "FeatureCollection"}, {"features", Json::array()}}}};
    for (const std::string type : {"line", "circle", "fill", "fill-extrusion"}) {
        Json paint = {{type + "-color", Json::array({"to-color", Json::array({"get", "color"})})}};
        if (type == "fill-extrusion") {
            paint["fill-extrusion-base"] = Json::array({"get", "bottom"});
            paint["fill-extrusion-height"] = Json::array({"get", "top"});
        } else
            paint[type + "-opacity"] = Json::array({"get", "opacity"});
        if (type == "line")
            paint["line-width"] = Json::array({"get", "width"});
        if (type == "circle")
            paint["circle-radius"] = Json::array({"get", "width"});
        style["layers"].push_back({{"id", "earthforge-geo-" + type},
                                   {"source", source},
                                   {"type", type},
                                   {"filter", Json::array({"==", "pass", type})},
                                   {"paint", paint}});
    }
}
/** @brief Replace the GeoJSON source using resolved geographic commands.
 * @param style Active native style.
 * @param snapshot Borrowed geometry or null to clear.
 * @param theme Per-view paint overrides.
 * @param zoom Current display level.
 */
inline void publish_geography(mbgl::style::Style& style, const Geography* snapshot,
                              const Theme& theme, double zoom) {
    constexpr double degrees = 180 / std::numbers::pi;
    mbgl::FeatureCollection collection;
    double opacity = 0.8;
    if (snapshot)
        for (auto d : geographic_draws(*snapshot, theme, zoom)) {
            auto add = [&](auto geometry, const std::string& pass, double bottom = 0,
                           double top = 0) {
                mapbox::feature::feature<double> item;
                item.geometry = std::move(geometry);
                char color[8];
                std::snprintf(color, sizeof color, "#%06x", unsigned(d.rgb));
                item.properties.emplace("color", std::string(color));
                item.properties.emplace("pass", pass);
                item.properties.emplace("opacity", d.opacity);
                item.properties.emplace("width", d.width_px);
                item.properties.emplace("bottom", bottom);
                item.properties.emplace("top", top);
                collection.push_back(std::move(item));
            };
            if (const auto* b = std::get_if<BuildingFeature>(&d.feature->data)) {
                mapbox::geometry::polygon<double> polygon;
                for (const auto& ring : d.feature->paths) {
                    auto& path = polygon.emplace_back();
                    for (auto [x, y] : ring)
                        path.emplace_back(x * degrees, y * degrees);
                }
                if (d.extrude)
                    opacity = d.opacity;
                add(std::move(polygon), d.extrude ? "fill-extrusion" : "fill", b->minimum_height_m,
                    b->height_m.value_or(0));
            } else
                for (const auto& path : d.feature->paths) {
                    if (path.size() == 1) {
                        add(mapbox::geometry::point<double>{path[0].longitude_rad * degrees,
                                                            path[0].latitude_rad * degrees},
                            "circle");
                        continue;
                    }
                    for (const auto& part : split_antimeridian(path)) {
                        mapbox::geometry::line_string<double> line;
                        for (auto [x, y] : part)
                            line.emplace_back(x * degrees, y * degrees);
                        add(std::move(line), "line");
                    }
                }
        }
    auto* raw = style.getSource("earthforge-geography");
    auto* source = raw ? raw->as<mbgl::style::GeoJSONSource>() : nullptr;
    auto* layer = style.getLayer("earthforge-geo-fill-extrusion");
    if (!source || !layer || std::string_view(layer->getTypeInfo()->type) != "fill-extrusion")
        throw std::runtime_error("Missing static geography style");
    static_cast<mbgl::style::FillExtrusionLayer*>(layer)->setFillExtrusionOpacity(
        mbgl::style::PropertyValue<float>(static_cast<float>(opacity)));
    source->setGeoJSON(mbgl::GeoJSON{std::move(collection)});
}
} // namespace earthforge::detail
