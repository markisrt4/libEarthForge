#include "earthforge/backends/native.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include <mbgl/gfx/headless_frontend.hpp>
#include <mbgl/map/map.hpp>
#include <mbgl/style/style.hpp>
#include <mbgl/util/run_loop.hpp>
#include <nlohmann/json.hpp>
#include <bit>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace earthforge {
namespace {
constexpr double radians = std::numbers::pi / 180;
using Json = nlohmann::json;

std::string style_json(const BoundarySnapshot* snapshot,
                       std::span<const OverlayPrimitive> primitives) {
    Json style = {{"version", 8}, {"sources", Json::object()}, {"layers", Json::array()}};
    style["layers"].push_back({{"id","base"}, {"type","background"},
                                {"paint", {{"background-color","#172838"}}}});

    unsigned index = 0;
    if (snapshot) for (const auto& region : snapshot->regions) {
        const auto stroke = boundary_style(region.kind, region.emphasized);
        auto lines = Json::array();
        for (const auto& path : region.paths) {
            auto line = Json::array();
            for (auto point : path)
                line.push_back({point.longitude_rad / radians, point.latitude_rad / radians});
            lines.push_back(std::move(line));
        }
        const auto id = "boundary-" + std::to_string(index++);
        style["sources"][id] = {{"type","geojson"}, {"data", {
            {"type","MultiLineString"}, {"coordinates",std::move(lines)}}}};
        char color[8];
        std::snprintf(color, sizeof color, "#%06x", static_cast<unsigned>(stroke.rgb));
        const double fraction = std::popcount(stroke.dash_pattern) / 16.0;
        const double period = stroke.dash_length_px / stroke.width_px;
        style["layers"].push_back({{"id",id}, {"type","line"}, {"source",id},
            {"paint", {{"line-color",std::string(color)}, {"line-opacity",stroke.opacity},
                       {"line-width",stroke.width_px},
                       {"line-dasharray",{period*fraction,period*(1-fraction)}}}}});
    }
    for (const auto& primitive : primitives) {
        const bool marker = primitive.vertices.size() == 1;
        const auto id = "overlay-" + std::to_string(index++);
        auto coords = Json::array();
        for (const auto& p : primitive.vertices)
            coords.push_back({p.longitude_rad/radians, p.latitude_rad/radians});
        const Json geometry = {{"type",marker ? "Point" : "LineString"},
                               {"coordinates",marker ? coords.at(0) : coords}};
        style["sources"][id] = {{"type","geojson"}, {"data",geometry}};
        char color[8];
        std::snprintf(color, sizeof color, "#%06x", static_cast<unsigned>(primitive.rgb));
        const std::string type = marker ? "circle" : "line";
        Json paint = {{type+"-color",std::string(color)}, {type+"-opacity",primitive.opacity}};
        if (marker) paint["circle-radius"] = primitive.size_px/2;
        else paint["line-width"] = primitive.size_px;
        style["layers"].push_back({{"id",id}, {"type",type}, {"source",id}, {"paint",paint}});
    }
    return style.dump();
}

class MapLibreRenderer final : public RendererIf, public CameraIf {
public:
    MapLibreRenderer(CreditSink credit, ImageSink image)
        : credit_(std::move(credit)), image_(std::move(image)) {
        if (!credit_ || !image_) throw std::invalid_argument("Missing MapLibre output sink");
    }
    RendererCapabilities capabilities() const noexcept override {
        return {.styled_boundaries=true, .offscreen=true, .headless=true, .desktop_gl=true, .overlay_primitives=true};
    }
    CameraIf* camera() noexcept override { return this; }
    MapCamera view() const override {
        const auto pose = map_.getCameraOptions();
        return {{pose.center->longitude() * radians, pose.center->latitude() * radians},
                pose.zoom.value(), pose.bearing.value() * radians, pose.pitch.value() * radians};
    }
private:
    bool apply_view(const MapCamera& pose) override {
        if (std::abs(pose.center.latitude_rad) > 1.4844222297453324 ||
            pose.zoom_level < 0 || pose.zoom_level > 20 || pose.pitch_rad > std::numbers::pi/3)
            return false;
        map_.jumpTo(mbgl::CameraOptions()
            .withCenter(mbgl::LatLng(pose.center.latitude_rad/radians,
                                     pose.center.longitude_rad/radians))
            .withZoom(pose.zoom_level).withPitch(pose.pitch_rad/radians)
            .withBearing(std::remainder(pose.bearing_rad, 2*std::numbers::pi)/radians));
        return true;
    }
    bool submit_frame(Viewport viewport, const BoundarySnapshot* snapshot,
                      std::span<const OverlayPrimitive> primitives) override {
        if (viewport.width_px > 16384 || viewport.height_px > 16384) return false;
        const mbgl::Size size{viewport.width_px, viewport.height_px};
        if (frontend_.getSize() != size) {
            frontend_.setSize(size);
            map_.setSize(size);
        }
        auto style = style_json(snapshot, primitives);
        if (style != style_) {
            map_.getStyle().loadJSON(style);
            style_ = std::move(style);
        }
        auto result = frontend_.render(map_);
        credit_(snapshot ? std::string_view(snapshot->attribution) : std::string_view{});
        image_(viewport, {result.image.data.get(), result.image.bytes()});
        return true;
    }
    CreditSink credit_;
    ImageSink image_;
    mbgl::util::RunLoop loop_;
    mbgl::HeadlessFrontend frontend_{mbgl::Size{1280,720}, 1.0f};
    mbgl::Map map_{frontend_, mbgl::MapObserver::nullObserver(),
        mbgl::MapOptions().withMapMode(mbgl::MapMode::Static).withSize({1280,720}),
        mbgl::ResourceOptions()};
    std::string style_;
};
}
std::unique_ptr<RendererIf> make_maplibre(CreditSink credit, ImageSink image) {
    return std::make_unique<MapLibreRenderer>(std::move(credit), std::move(image));
}
}
