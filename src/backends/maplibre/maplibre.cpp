#include "earthforge/backends/native.hpp"
#include "earthforge/graphics/vehicle_marker.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include "geography.hpp"
#include "map_renderer_frontend.hpp"
#include "runtime_style.hpp"
#include <GLES2/gl2.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <map>
#include <mbgl/gfx/backend_scope.hpp>
#include <mbgl/gfx/headless_frontend.hpp>
#include <mbgl/gl/renderable_resource.hpp>
#include <mbgl/gl/renderer_backend.hpp>
#include <mbgl/map/map.hpp>
#include <mbgl/renderer/renderer.hpp>
#include <mbgl/style/image.hpp>
#include <mbgl/style/layers/raster_layer.hpp>
#include <mbgl/style/layers/symbol_layer.hpp>
#include <mbgl/style/sources/raster_source.hpp>
#include <mbgl/style/sources/geojson_source.hpp>
#include <mbgl/style/style.hpp>
#include <mbgl/util/async_task.hpp>
#include <mbgl/util/run_loop.hpp>
#include <nlohmann/json.hpp>
#include <numbers>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace earthforge {
namespace {
constexpr double radians = std::numbers::pi / 180;
using Json = nlohmann::json;

using LayerOrder = std::array<Layer, 5>;
/** @brief Build an overlay source identifier.
 * @param layer Presentation group.
 * @param type Primitive category.
 * @return Stable native identifier.
 */
std::string group_id(Layer layer, const std::string& type) {
    return "earthforge-overlay-" + std::to_string(static_cast<unsigned>(layer)) + "-" + type;
}
/** @brief Initialize a GeoJSON source.
 * @return Empty feature collection.
 */
Json empty_collection() { return {{"type", "FeatureCollection"}, {"features", Json::array()}}; }
/** @brief Compose the base map and ordered overlay layers.
 * @param style Base style owned by this call.
 * @param snapshot Optional administrative geometry.
 * @param order Back-to-front group sequence.
 * @return Complete native style document.
 */
Json style_json(Json style, const BoundarySnapshot* snapshot, const LayerOrder& order) {
    if (style.is_null()) {
        style = {{"version", 8}, {"sources", Json::object()}, {"layers", Json::array()}};
        style["layers"].push_back(
            {{"id", "base"}, {"type", "background"}, {"paint", {{"background-color", "#172838"}}}});
    }
    detail::geographic_layers(style);
    unsigned index = 0;
    auto boundaries = [&] {
        if (snapshot)
            for (const auto& region : snapshot->regions) {
                const auto stroke = boundary_style(region.kind, region.emphasized);
                auto lines = Json::array();
                for (const auto& path : region.paths) {
                    auto line = Json::array();
                    for (auto point : path)
                        line.push_back(
                            {point.longitude_rad / radians, point.latitude_rad / radians});
                    lines.push_back(std::move(line));
                }
                const auto id = "boundary-" + std::to_string(index++);
                style["sources"][id] = {
                    {"type", "geojson"},
                    {"data", {{"type", "MultiLineString"}, {"coordinates", std::move(lines)}}}};
                char color[8];
                std::snprintf(color, sizeof color, "#%06x", static_cast<unsigned>(stroke.rgb));
                const double fraction = stroke.visible_px() / stroke.dash_length_px;
                const double period = stroke.dash_length_px / stroke.width_px;
                const bool subdued = region.kind == BoundaryKind::country && !region.emphasized;
                const Json opacity =
                    subdued
                        ? Json::array({"interpolate", Json::array({"linear"}),
                                       Json::array({"zoom"}), 0, 0.35, 4, 0.45, 7, 0.55, 10, 0.65})
                        : Json(stroke.opacity);
                const Json width =
                    subdued ? Json::array({"interpolate", Json::array({"linear"}),
                                           Json::array({"zoom"}), 0, 0.6, 4, 0.8, 7, 1.0, 10, 1.2})
                            : Json(stroke.width_px);
                style["layers"].push_back(
                    {{"id", id},
                     {"type", "line"},
                     {"source", id},
                     {"paint",
                      {{"line-color", std::string(color)},
                       {"line-opacity", opacity},
                       {"line-width", width},
                       {"line-dasharray", {period * fraction, period * (1 - fraction)}}}}});
            }
    };
    // All semantic groups exist even when their feature collections are empty.
    for (const auto layer : order) {
        if (layer == Layer::boundaries) {
            boundaries();
            continue;
        }
        for (const std::string type : {"line", "circle", "symbol"}) {
            const auto id = group_id(layer, type);
            style["sources"][id] = {{"type", "geojson"}, {"data", empty_collection()}};
            Json entry = {{"id", id}, {"type", type}, {"source", id}};
            if (type == "symbol") {
                entry["layout"] = {{"icon-image", Json::array({"get", "icon"})},
                                   {"icon-rotate", Json::array({"get", "heading"})},
                                   {"symbol-sort-key", Json::array({"get", "order"})},
                                   {"icon-rotation-alignment", "map"},
                                   {"icon-pitch-alignment", "viewport"},
                                   {"icon-allow-overlap", true},
                                   {"icon-ignore-placement", true}};
                if (style.contains("glyphs")) {
                    auto& layout = entry["layout"];
                    layout["text-field"] = Json::array({"get", "label"});
                    layout["text-font"] = Json::array({"KlokanTech Noto Sans CJK Regular"});
                    layout["text-offset"] = Json::array({0, 1.6});
                    layout["text-size"] = 12;
                    layout["text-optional"] = true;
                    entry["paint"] = {{"text-color", "#ffffff"},
                                      {"text-halo-color", "#162131"},
                                      {"text-halo-width", 1}};
                }
            } else {
                entry["paint"] = {
                    {type + "-color", Json::array({"to-color", Json::array({"get", "color"})})},
                    {type + "-opacity", Json::array({"get", "opacity"})},
                    {type == "line" ? "line-width" : "circle-radius",
                     Json::array({"get", "size"})}};
                entry["layout"] = {{type + "-sort-key", Json::array({"get", "order"})}};
            }
            style["layers"].push_back(std::move(entry));
        }
    }
    return style;
}

// Own cached values: incoming snapshots and primitive spans are borrowed.
/** @brief Compare incoming and retained boundary data.
 * @param current Borrowed snapshot or null.
 * @param cached Previous snapshot.
 * @return Whether the existing boundary presentation can be reused.
 */
bool same_boundaries(const BoundarySnapshot* current,
                     const std::optional<BoundarySnapshot>& cached) {
    if (!current || !cached)
        return !current && !cached;
    return current->regions.size() == cached->regions.size() &&
           std::equal(current->regions.begin(), current->regions.end(), cached->regions.begin(),
                      [](const auto& a, const auto& b) {
                          return a.kind == b.kind && a.emphasized == b.emphasized &&
                                 a.paths == b.paths;
                      });
}
/** @brief Resolve generic or legacy marker orientation.
 * @param p Borrowed primitive.
 * @return Clockwise heading in radians when present.
 */
std::optional<double> rotation(const OverlayPrimitive& p) {
    return p.heading_rad ? p.heading_rad : p.vehicle_heading_rad;
}
/** @brief Owned comparison data for skipping unchanged overlay uploads.
 */
struct PrimitiveState {
    Polyline vertices;             ///< Owned WGS84 coordinates in radians.
    std::uint32_t rgb;             ///< Packed straight sRGB.
    double size_px;                ///< Line width or marker diameter in pixels.
    double opacity;                ///< Coverage multiplier.
    std::optional<double> heading; ///< Optional clockwise heading in radians.
    std::string icon, label;       ///< Sprite key and caption.
    /** @brief Compare all source properties used for drawing.
     * @param p Candidate frame primitive.
     * @return Whether the cached representation remains valid.
     */
    bool matches(const OverlayPrimitive& p) const {
        return rgb == p.rgb && size_px == p.size_px && opacity == p.opacity &&
               heading == rotation(p) && icon == p.icon_key && label == p.label &&
               std::equal(vertices.begin(), vertices.end(), p.vertices.begin(), p.vertices.end());
    }
};
/** @brief Convert WGS84 overlay vertices to GeoJSON coordinates.
 * @param vertices Nonempty longitude-first positions in radians.
 * @return Point or line in degrees.
 */
mapbox::geometry::geometry<double> overlay_geometry(std::span<const GeographicPoint> vertices) {
    if (vertices.size() == 1)
        return mapbox::geometry::point<double>{vertices.front().longitude_rad / radians,
                                               vertices.front().latitude_rad / radians};
    mapbox::geometry::line_string<double> line;
    line.reserve(vertices.size());
    for (const auto& p : vertices)
        line.emplace_back(p.longitude_rad / radians, p.latitude_rad / radians);
    return line;
}
/** @brief Select a native overlay source.
 * @param p Primitive to route.
 * @return Layer-relative line, point or oriented marker slot in the source array.
 */
std::size_t group_index(const OverlayPrimitive& p) {
    return static_cast<std::size_t>(p.layer) * 3 + (rotation(p)              ? 2
                                                    : p.vertices.size() == 1 ? 1
                                                                             : 0);
}
/** @brief Bounded percentile samples with whole-run timing totals.
 */
struct StageSamples {
    std::vector<double> values;    ///< First 18000 durations in milliseconds.
    double total = 0, maximum = 0; ///< Sum and peak duration in milliseconds.
    std::size_t count = 0;         ///< Total observations including unsampled durations.
    /** @brief Record a stage duration.
     * @param ms Elapsed milliseconds.
     */
    void add(double ms) {
        ++count;
        total += ms;
        maximum = std::max(maximum, ms);
        if (values.size() < 18000)
            values.push_back(ms);
    }
    /** @brief Print stage statistics when samples exist.
     * @param name Stage label.
     */
    void report(const char* name) {
        if (!count)
            return;
        std::sort(values.begin(), values.end());
        const auto percentile = [&](double p) {
            return values.at(static_cast<std::size_t>(std::ceil(p * values.size())) - 1);
        };
        std::fprintf(stderr,
                     "MapLibre stage %s count=%zu mean_ms=%.3f p50_ms=%.3f p95_ms=%.3f p99_ms=%.3f "
                     "max_ms=%.3f percentile_samples=%zu\n",
                     name, count, total / count, percentile(0.5), percentile(0.95),
                     percentile(0.99), maximum, values.size());
    }
};

/** @brief Adapt the host graphics context and default framebuffer for MapLibre.
 */
class WindowBackend final : public mbgl::gl::RendererBackend, public mbgl::gfx::Renderable {
    /** @brief Bind and present the host framebuffer.
     */
    class Resource final : public mbgl::gl::RenderableResource {
        WindowBackend& owner_; ///< Enclosing graphics backend.
      public:
        /** @brief Attach to the enclosing backend.
         * @param owner Backend outliving this resource.
         */
        explicit Resource(WindowBackend& owner) : owner_(owner) {}
        /** @brief Bind framebuffer zero and restore the window viewport.
         */
        void bind() override {
            owner_.setFramebufferBinding(0);
            owner_.linearize_window_writes();
            owner_.setViewport(0, 0, owner_.getSize());
        }
        /** @brief Present through the host swap callback.
         */
        void swap() override { owner_.swap_window(); }
    };
    MapWindow host_;             ///< Host window callbacks.
    bool linear_writes_ = false; ///< Whether to disable framebuffer sRGB conversion.
    /** @brief Disable automatic sRGB conversion when the context supports it.
     */
    void linearize_window_writes() {
        if (linear_writes_)
            glDisable(0x8DB9); // GL_FRAMEBUFFER_SRGB_EXT
    }
    double last_swap_s_ = 0; ///< Most recent successful swap in seconds.
    double swap_ms_ = 0;     ///< Accumulated presentation milliseconds.
    std::size_t swaps_ = 0;  ///< Completed host presentations.
    /** @brief Time and count a host presentation.
     */
    void swap_window() {
        const auto start = std::chrono::steady_clock::now();
        host_.swap();
        last_swap_s_ =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        swap_ms_ += last_swap_s_ * 1000;
        ++swaps_;
    }

  public:
    /** @brief Read presentation time.
     * @return Cumulative swap duration in milliseconds.
     */
    double swap_ms() const { return swap_ms_; }
    /** @brief Read swap latency. @return Latest successful swap duration in seconds. */
    double last_swap_s() const { return last_swap_s_; }
    /** @brief Read presentation count.
     * @return Completed swaps.
     */
    std::size_t swaps() const { return swaps_; }
    /** @brief Attach the host window.
     * @param host Owned graphics callbacks and dimensions.
     */
    explicit WindowBackend(MapWindow host)
        : mbgl::gl::RendererBackend(mbgl::gfx::ContextMode::Unique),
          mbgl::gfx::Renderable({1280, 720}, std::make_unique<Resource>(*this)),
          host_(std::move(host)) {
        if (!host_.activate || !host_.deactivate || !host_.swap || !host_.proc)
            throw std::invalid_argument("Incomplete MapLibre window callbacks");
        host_.activate();
        const auto* extensions = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
        linear_writes_ =
            extensions && std::string_view(extensions).find("GL_EXT_sRGB_write_control") !=
                              std::string_view::npos;
        linearize_window_writes();
        host_.deactivate();
        if (std::getenv("EARTHFORGE_PROFILE") || std::getenv("EARTHFORGE_PROFILE_SUMMARY"))
            std::fprintf(stderr, "MapLibre window linear writes=%d\n", int(linear_writes_));
    }
    mbgl::gfx::Renderable& getDefaultRenderable() override { return *this; }
    /** @brief Update drawable dimensions.
     * @param value New framebuffer size in pixels.
     */
    void resize(mbgl::Size value) { size = value; }
    void activate() override {
        host_.activate();
        linearize_window_writes();
    }
    void deactivate() override { host_.deactivate(); }
    mbgl::gl::ProcAddress getExtensionFunctionPointer(const char* name) override {
        return reinterpret_cast<mbgl::gl::ProcAddress>(host_.proc(name));
    }
    void updateAssumedState() override {
        assumeFramebufferBinding(0);
        setViewport(0, 0, size);
    }
};

/** @brief MapLibre renderer targeting a host window or premultiplied RGBA frames. */
class MapLibreRenderer final : public RendererIf, public CameraIf {
  public:
    /** @brief Bind synchronous output callbacks.
     * @param credit Attribution receiver.
     * @param image Receiver of borrowed premultiplied frames.
     * @param base_style Offline style from a map pack, or empty.
     * @param window Optional host context and presentation callbacks for windowed drawing.
     */
    MapLibreRenderer(CreditSink credit, ImageSink image, std::string base_style,
                     std::optional<MapWindow> window = std::nullopt)
        : credit_(std::move(credit)), image_(std::move(image)) {
        if (!base_style.empty())
            base_ = Json::parse(base_style);
        if (!credit_ || (!window && !image_))
            throw std::invalid_argument("Missing MapLibre output sink");
        if (window) {
            window_ = std::make_unique<WindowBackend>(std::move(*window));
            window_frontend_ = std::make_unique<MapRendererFrontend>(
                std::make_unique<mbgl::Renderer>(*window_, 1.0f), *window_,
                [this] { invalidate_.send(); });
        } else {
            frontend_ = std::make_unique<mbgl::HeadlessFrontend>(mbgl::Size{1280, 720}, 1.0f);
        }
        map_ = std::make_unique<mbgl::Map>(
            window_ ? static_cast<mbgl::RendererFrontend&>(*window_frontend_)
                    : static_cast<mbgl::RendererFrontend&>(*frontend_),
            mbgl::MapObserver::nullObserver(),
            mbgl::MapOptions()
                .withMapMode(window_ ? mbgl::MapMode::Continuous : mbgl::MapMode::Static)
                .withSize({1280, 720}),
            mbgl::ResourceOptions());
    }
    /** @brief Release native resources and report requested profiling summaries.
     */
    ~MapLibreRenderer() override {
        if (summary_) {
            std::fprintf(stderr,
                         "MapLibre summary style_reloads=%zu source_updates=%zu source_skips=%zu "
                         "features_uploaded=%zu\n",
                         reloads_, updates_, skips_, features_);
            std::fprintf(stderr, "MapLibre raster additions=%zu removals=%zu paint_updates=%zu\n",
                         raster_additions_, raster_removals_, raster_paint_updates_);
            prepare_samples_.report("prepare");
            render_samples_.report("render_readback");
            render_wait_samples_.report("render_wait");
            if (!window_)
                readback_samples_.report("readback");
            present_samples_.report("present");
            if (window_) {
                swap_samples_.report("window_swap");
                std::fprintf(stderr, "MapLibre window swaps=%zu\n", window_->swaps());
            }
        }
    }
    PresentationStatistics presentation_statistics() const noexcept override {
        if (!window_)
            return {};
        // No-swap submissions return before frames_ advances. A redraw can swap repeatedly.
        return PresentationStatistics::snapshot(statistics(), frames_, window_->swaps(),
                                                window_->last_swap_s(), window_->swap_ms() / 1000);
    }
    RendererCapabilities capabilities() const noexcept override {
        return {.styled_boundaries = true,
                .offscreen = !window_,
                .headless = !window_,
                .desktop_gl = true,
                .overlay_primitives = true,
                .entity_icons = true,
                .entity_labels = base_.contains("glyphs"),
                .raster_overlays = true,
                .geography = true};
    }
    /** @brief Combine native style and shared feature support.
     * @param feature Semantic group.
     * @return Available paint channels.
     */
    StyleSupport style_support(MapFeature feature) const noexcept override {
        const auto a = bindings_.support(feature), b = geographic_support(feature);
        return {a.color || b.color, a.opacity || b.opacity, a.width || b.width,
                a.visibility || b.visibility};
    }
    bool set_raster_overlay(const RasterOverlay& overlay) override {
        if (overlay.id.empty() || overlay.id.size() > 64 ||
            overlay.id.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") !=
                std::string::npos ||
            !std::isfinite(overlay.opacity) || overlay.opacity < 0 || overlay.opacity > 1 ||
            overlay.maximum_zoom > 22)
            return false;
        if (overlay.enabled &&
            (!(overlay.tile_url.starts_with("https://") ||
               overlay.tile_url.starts_with("http://")) ||
             overlay.tile_url.size() > 8192 || overlay.tile_url.find("{z}") == std::string::npos ||
             overlay.tile_url.find("{x}") == std::string::npos ||
             overlay.tile_url.find("{y}") == std::string::npos))
            return false;
        if (!overlay.enabled) {
            raster_dirty_ |= rasters_.erase(overlay.id) != 0;
            return true;
        }
        const auto it = rasters_.find(overlay.id);
        if (it != rasters_.end() && it->second == overlay)
            return true;
        if (it == rasters_.end() && rasters_.size() >= 8)
            return false;
        rasters_.insert_or_assign(overlay.id, overlay);
        raster_dirty_ = true;
        return true;
    }
    std::optional<ScreenPoint> project_ground(GeographicPoint point) const override {
        if (!valid_point(point))
            return {};
        const auto pixel = map_->pixelForLatLng(
            mbgl::LatLng(point.latitude_rad / radians, point.longitude_rad / radians));
        if (!std::isfinite(pixel.x) || !std::isfinite(pixel.y))
            return {};
        return ScreenPoint{pixel.x, pixel.y};
    }
    std::optional<GeographicPoint> unproject_ground(ScreenPoint pixel) const override {
        if (!std::isfinite(pixel.x_px) || !std::isfinite(pixel.y_px))
            return {};
        const auto coordinate = map_->latLngForPixel({pixel.x_px, pixel.y_px});
        GeographicPoint point{
            std::remainder(coordinate.longitude() * radians, 2 * std::numbers::pi),
            coordinate.latitude() * radians};
        return valid_point(point) ? std::optional<GeographicPoint>(point) : std::nullopt;
    }
    CameraLimits limits() const noexcept override {
        return {0, 20, 1.4844222297453324, std::numbers::pi / 3};
    }
    CameraIf* camera() noexcept override { return this; }
    MapCamera view() const override {
        const auto pose = map_->getCameraOptions();
        return {{pose.center->longitude() * radians, pose.center->latitude() * radians},
                pose.zoom.value(),
                pose.bearing.value() * radians,
                pose.pitch.value() * radians};
    }

  private:
    bool apply_view(const MapCamera& pose) override {
        map_->jumpTo(
            mbgl::CameraOptions()
                .withCenter(mbgl::LatLng(pose.center.latitude_rad / radians,
                                         pose.center.longitude_rad / radians))
                .withZoom(pose.zoom_level)
                .withPitch(pose.pitch_rad / radians)
                .withBearing(std::remainder(pose.bearing_rad, 2 * std::numbers::pi) / radians));
        return true;
    }
    /** @brief Reconcile only changed raster sources and layers on the owner thread. */
    void sync_rasters() {
        auto& style = map_->getStyle();
        for (const auto& [key, raster] : rasters_) {
            const auto id = "earthforge-raster-" + key;
            if (!applied_rasters_.contains(key) &&
                (style.getSource(id) || style.getLayer(id)))
                throw std::runtime_error("Raster identifier collision");
        }
        for (auto it = applied_rasters_.begin(); it != applied_rasters_.end();) {
            const auto next = rasters_.find(it->first);
            if (next != rasters_.end() && next->second.tile_url == it->second.tile_url &&
                next->second.maximum_zoom == it->second.maximum_zoom) {
                ++it;
                continue;
            }
            const auto id = "earthforge-raster-" + it->first;
            style.removeLayer(id);
            style.removeSource(id);
            it = applied_rasters_.erase(it);
            ++raster_removals_;
        }
        // Insert in reverse key order before the first semantic overlay, preserving
        // the same deterministic stacking as the initial style document.
        std::optional<std::string> before;
        for (const auto* layer : style.getLayers()) {
            if (layer->getID().starts_with("earthforge-overlay-")) {
                before = layer->getID();
                break;
            }
        }
        for (auto it = rasters_.rbegin(); it != rasters_.rend(); ++it) {
            const auto& [key, raster] = *it;
            const auto id = "earthforge-raster-" + key;
            auto old = applied_rasters_.find(key);
            if (old == applied_rasters_.end()) {
                mbgl::Tileset tiles({raster.tile_url},
                                    {0, static_cast<std::uint8_t>(raster.maximum_zoom)});
                auto source = std::make_unique<mbgl::style::RasterSource>(id, tiles, 256);
                auto layer = std::make_unique<mbgl::style::RasterLayer>(id, id);
                layer->setRasterOpacity(static_cast<float>(raster.opacity));
                style.addSource(std::move(source));
                try {
                    style.addLayer(std::move(layer), before);
                } catch (...) {
                    style.removeSource(id);
                    throw;
                }
                ++raster_additions_;
            } else if (old->second.opacity != raster.opacity) {
                auto* layer = style.getLayer(id);
                if (!layer)
                    throw std::runtime_error("Missing raster layer");
                static_cast<mbgl::style::RasterLayer*>(layer)->setRasterOpacity(
                    static_cast<float>(raster.opacity));
                ++raster_paint_updates_;
            }
            applied_rasters_.insert_or_assign(key, raster);
            before = id;
        }
        raster_dirty_ = false;
    }
    bool submit_frame(Viewport viewport, const BoundarySnapshot* snapshot,
                      std::span<const OverlayPrimitive> primitives,
                      std::size_t boundary_index) override {
        if (viewport.width_px > 16384 || viewport.height_px > 16384)
            return false;
        const mbgl::Size size{viewport.width_px, viewport.height_px};
        if ((window_ ? window_->getSize() : frontend_->getSize()) != size) {
            if (window_)
                window_->resize(size);
            else
                frontend_->setSize(size);
            map_->setSize(size);
        }
        const auto begin = std::chrono::steady_clock::now();
        // Recover visible group ordering from the shared ordered primitive stream.
        std::vector<Layer> visible;
        for (std::size_t i = 0; i <= primitives.size(); ++i) {
            if (i == boundary_index && snapshot)
                visible.push_back(Layer::boundaries);
            if (i < primitives.size() && (visible.empty() || visible.back() != primitives[i].layer))
                visible.push_back(primitives[i].layer);
        }
        auto next_order = order_;
        // Reorder only visible slots; absent groups retain their previous slots.
        std::size_t next = 0;
        for (auto& layer : next_order)
            if (std::find(visible.begin(), visible.end(), layer) != visible.end())
                layer = visible.at(next++);
        const bool reload = !loaded_ || next_order != order_ ||
                            !same_boundaries(snapshot, boundaries_);
        if (reload) {
            loaded_ = false;
            auto style = style_json(base_, snapshot, next_order);
            auto& layers = style["layers"];
            auto insertion = std::find_if(layers.begin(), layers.end(), [](const Json& layer) {
                return layer.at("id").get<std::string>().starts_with("earthforge-overlay-");
            });
            for (const auto& [key, raster] : rasters_) {
                const auto id = "earthforge-raster-" + key;
                if (style["sources"].contains(id) ||
                    std::any_of(layers.begin(), layers.end(), [&](const Json& layer) {
                        return layer.at("id") == id;
                    }))
                    throw std::runtime_error("Raster source identifier collision");
                style["sources"][id] = {{"type", "raster"},
                                        {"tiles", {raster.tile_url}},
                                        {"tileSize", 256},
                                        {"maxzoom", raster.maximum_zoom}};
                insertion =
                    layers.insert(insertion, Json{{"id", id},
                                                  {"type", "raster"},
                                                  {"source", id},
                                                  {"paint", {{"raster-opacity", raster.opacity}}}});
                ++insertion;
            }
            const auto saved_camera = map_->getCameraOptions();
            map_->getStyle().loadJSON(style.dump());
            map_->jumpTo(saved_camera);
            mbgl::PremultipliedImage icon(mbgl::Size{vehicle_icon_size_px, vehicle_icon_size_px});
            const auto& pixels = vehicle_pixels();
            std::copy(pixels.begin(), pixels.end(), icon.data.get());
            map_->getStyle().addImage(std::make_unique<mbgl::style::Image>(
                "orc-vehicle-chevron", std::move(icon), 2.0f, false));
            if (base_.contains("glyphs")) {
                mbgl::PremultipliedImage empty(mbgl::Size{1, 1});
                std::fill_n(empty.data.get(), 4, 0);
                map_->getStyle().addImage(std::make_unique<mbgl::style::Image>(
                    "entity-caption", std::move(empty), 1.0f, false));
            }
            images_.clear();
            bindings_.bind(map_->getStyle().getLayers());
            boundaries_ = snapshot ? std::optional<BoundarySnapshot>(*snapshot) : std::nullopt;
            order_ = next_order;
            cached_.clear();
            loaded_ = true;
            applied_rasters_ = rasters_;
            raster_dirty_ = false;
        } else if (raster_dirty_) {
            sync_rasters();
        }
        const double zoom = view().zoom_level;
        bindings_.apply(theme(), zoom);
        if (reload || geography_changed(zoom)) {
            detail::publish_geography(map_->getStyle(), geography(), theme(), zoom);
            geography_applied(zoom);
        }
        std::array<std::vector<const OverlayPrimitive*>, 15> groups;
        for (const auto& p : primitives) {
            if (p.icon) {
                auto& cached = images_[std::string(p.icon_key)];
                if (cached != p.icon) {
                    mbgl::PremultipliedImage pixels(
                        mbgl::Size{p.icon->width_px, p.icon->height_px});
                    std::copy(p.icon->rgba.begin(), p.icon->rgba.end(), pixels.data.get());
                    map_->getStyle().addImage(std::make_unique<mbgl::style::Image>(
                        "entity-sprite-" + std::string(p.icon_key), std::move(pixels), 1.0f,
                        false));
                    cached = p.icon;
                }
            }
            groups.at(group_index(p)).push_back(&p);
            if (!p.label.empty() && !rotation(p) && base_.contains("glyphs"))
                groups.at(static_cast<std::size_t>(p.layer) * 3 + 2).push_back(&p);
        }
        for (const auto layer : order_) {
            if (layer == Layer::boundaries)
                continue;
            for (const std::string type : {"line", "circle", "symbol"}) {
                const auto id = group_id(layer, type);
                auto& previous = cached_[id];
                const auto& group =
                    groups.at(static_cast<std::size_t>(layer) * 3 + (type == "symbol"   ? 2
                                                                     : type == "circle" ? 1
                                                                                        : 0));
                if (previous.size() == group.size() &&
                    std::equal(
                        previous.begin(), previous.end(), group.begin(),
                        [](const auto& state, const auto* p) { return state.matches(*p); })) {
                    ++skips_;
                    continue;
                }
                mbgl::FeatureCollection collection;
                collection.reserve(group.size());
                std::vector<PrimitiveState> replacement;
                replacement.reserve(group.size());
                for (const auto* p : group) {
                    char color[8];
                    std::snprintf(color, sizeof color, "#%06x", static_cast<unsigned>(p->rgb));
                    const auto angle = rotation(*p);
                    const double heading =
                        angle ? std::remainder(*angle, 2 * std::numbers::pi) / radians : 0;
                    mapbox::feature::feature<double> feature;
                    feature.geometry = overlay_geometry(p->vertices);
                    feature.properties.emplace("color", std::string(color));
                    feature.properties.emplace("opacity", p->opacity);
                    feature.properties.emplace("size",
                                               type == "circle" ? p->size_px / 2 : p->size_px);
                    if (type == "symbol") {
                        feature.properties.emplace(
                            "icon", p->icon ? "entity-sprite-" + std::string(p->icon_key)
                                            : std::string(angle ? "orc-vehicle-chevron"
                                                                : "entity-caption"));
                        feature.properties.emplace("label", std::string(p->label));
                    }
                    feature.properties.emplace("heading", heading);
                    feature.properties.emplace("order", static_cast<double>(replacement.size()));
                    collection.push_back(std::move(feature));
                    replacement.push_back({Polyline(p->vertices.begin(), p->vertices.end()), p->rgb,
                                           p->size_px, p->opacity, angle, std::string(p->icon_key),
                                           std::string(p->label)});
                }
                auto* existing = map_->getStyle().getSource(id);
                auto* geojson = existing ? existing->as<mbgl::style::GeoJSONSource>() : nullptr;
                if (!geojson)
                    throw std::runtime_error("Missing persistent semantic source");
                geojson->setGeoJSON(mbgl::GeoJSON{std::move(collection)});
                ++updates_;
                features_ += group.size();
                previous = std::move(replacement);
            }
        }
        if (reload)
            ++reloads_;
        const auto prepared = std::chrono::steady_clock::now();
        const double swap_before = window_ ? window_->swap_ms() : 0;
        // Match the pinned HeadlessFrontend::render implementation, but time
        // the still-render completion and image transfer separately.
        mbgl::PremultipliedImage pixels;
        std::exception_ptr error;
        bool complete = false;
        auto ready = prepared;
        auto read = prepared;
        if (window_) {
            // Service one native event-loop iteration; never wait for tile completion.
            // The invalidation callback owns window drawing and presentation.
            const auto swaps_before = window_->swaps();
            loop_.runOnce();
            ready = read = std::chrono::steady_clock::now();
            if (window_->swaps() == swaps_before)
                return true;
        } else {
            mbgl::gfx::BackendScope scope{graphics_backend()};
            map_->renderStill([&](const std::exception_ptr& e) {
                ready = std::chrono::steady_clock::now();
                error = e;
                if (!error) {
                    try {
                        if (!window_)
                            pixels = frontend_->readStillImage();
                    } catch (...) {
                        error = std::current_exception();
                    }
                }
                read = std::chrono::steady_clock::now();
                complete = true;
            });
            while (!complete)
                loop_.runOnce();
            if (error)
                std::rethrow_exception(error);
            if (!window_ && !pixels.valid())
                throw std::runtime_error("Invalid MapLibre framebuffer");
        }
        const auto rendered = std::chrono::steady_clock::now();
        if ((profile_ || summary_) && !reported_) {
            mbgl::gfx::BackendScope scope{graphics_backend()};
            for (const auto& [name, key] :
                 {std::pair{"vendor", GL_VENDOR}, std::pair{"renderer", GL_RENDERER},
                  std::pair{"version", GL_VERSION}}) {
                const auto* value = glGetString(key);
                std::fprintf(stderr, "MapLibre GL %s: %s\n", name,
                             value ? reinterpret_cast<const char*>(value) : "unavailable");
            }
            reported_ = true;
        }
        credit_(credits(snapshot));
        if (!window_)
            image_(viewport, {pixels.data.get(), pixels.bytes()});
        if (profile_ || summary_) {
            const auto end = std::chrono::steady_clock::now();
            const auto ms = [](auto duration) {
                return std::chrono::duration<double, std::milli>(duration).count();
            };
            if (summary_ && frames_ > 0) {
                prepare_samples_.add(ms(prepared - begin));
                render_samples_.add(ms(rendered - prepared));
                render_wait_samples_.add(ms(ready - prepared));
                if (!window_)
                    readback_samples_.add(ms(read - ready));
                present_samples_.add(ms(end - rendered));
                if (window_)
                    swap_samples_.add(window_->swap_ms() - swap_before);
            }
            if (profile_)
                std::fprintf(stderr,
                             "MapLibre frame reload=%d prepare_ms=%.3f render_readback_ms=%.3f "
                             "present_ms=%.3f\n",
                             int(reload), ms(prepared - begin), ms(rendered - prepared),
                             ms(end - rendered));
        }
        ++frames_;
        return true;
    }
    bool summary_ =
        std::getenv("EARTHFORGE_PROFILE_SUMMARY") != nullptr; ///< Collect aggregate timing data.
    StageSamples prepare_samples_, render_samples_,
        present_samples_; ///< Preparation, draw and presentation timings.
    StageSamples render_wait_samples_, readback_samples_,
        swap_samples_; ///< Wait, pixel transfer and swap timings.
    std::size_t frames_ = 0, updates_ = 0, skips_ = 0,
                features_ = 0; ///< Frame, source update, skipped update and feature counts.
    std::size_t reloads_ = 0;  ///< Native style load count.
    bool profile_ = std::getenv("EARTHFORGE_PROFILE") != nullptr; ///< Enable per-frame profiling.
    bool reported_ = false;                            ///< Whether diagnostics have been emitted.
    CreditSink credit_;                                ///< Visible attribution callback.
    ImageSink image_;                                  ///< Offscreen frame receiver.
    mbgl::util::RunLoop loop_;                         ///< Owning thread event loop.
    std::unique_ptr<WindowBackend> window_;            ///< Optional host graphics backend.
    std::unique_ptr<mbgl::HeadlessFrontend> frontend_; ///< Offscreen frontend when headless.
    std::unique_ptr<MapRendererFrontend> window_frontend_; ///< Renderer for host presentation.
    mbgl::util::AsyncTask invalidate_{[this] {
        if (window_frontend_)
            window_frontend_->render();
    }}; ///< Deferred window redraw.
    std::unique_ptr<mbgl::Map> map_; ///< Native map owned by the renderer.
    /** @brief Select the active rendering context.
     * @return Borrowed window or headless backend.
     */
    mbgl::gfx::RendererBackend& graphics_backend() {
        return window_ ? static_cast<mbgl::gfx::RendererBackend&>(*window_)
                       : *frontend_->getBackend();
    }
    runtime_style::Bindings bindings_; ///< Setters for the active native style.
    std::map<std::string, std::shared_ptr<const EntityIcon>>
        images_;                                   ///< Shared artwork indexed by sprite key.
    std::map<std::string, RasterOverlay> rasters_; ///< Active raster requests.
    std::map<std::string, RasterOverlay> applied_rasters_; ///< Installed raster requests.
    bool raster_dirty_ = false; ///< Pending native raster reconciliation.
    std::size_t raster_additions_ = 0, raster_removals_ = 0,
                raster_paint_updates_ = 0; ///< Incremental raster mutation counts.
    Json base_;                                    ///< Original offline style.
    bool loaded_ = false;                          ///< Whether a style has been installed.
    LayerOrder order_{Layer::boundaries, Layer::route, Layer::pois, Layer::entities,
                      Layer::foreground};        ///< Installed overlay order.
    std::optional<BoundarySnapshot> boundaries_; ///< Boundary data used for style reuse.
    std::map<std::string, std::vector<PrimitiveState>>
        cached_; ///< Last uploaded primitives by source.
};
} // namespace
std::unique_ptr<RendererIf> make_maplibre(CreditSink credit, ImageSink image,
                                          std::string base_style) {
    return std::make_unique<MapLibreRenderer>(std::move(credit), std::move(image),
                                              std::move(base_style));
}
std::unique_ptr<RendererIf> make_maplibre_window(CreditSink credit, MapWindow window,
                                                 std::string base_style) {
    return std::make_unique<MapLibreRenderer>(std::move(credit), ImageSink{}, std::move(base_style),
                                              std::move(window));
}
} // namespace earthforge
