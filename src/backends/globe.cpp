#include "globe.hpp"
#include "globe_stats.hpp"
#include "building_mesh.hpp"
#include "earthforge/graphics/vehicle_marker.hpp"
#include "earthforge/layers/boundary_style.hpp"
#include "earthforge/layers/geographic_style.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <mathforge/core/angles.hpp>
#include <numbers>
#include <osg/AutoTransform>
#include <osg/BlendFunc>
#include <osg/Depth>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/LineWidth>
#include <osg/Point>
#include <osg/Program>
#include <osg/Shader>
#include <osg/Texture2D>
#include <osg/Uniform>
#include <osgDB/DatabasePager>
#include <osgDB/ImagePager>
#include <osgViewer/Viewer>
#include <stdexcept>
#include <utility>

namespace earthforge::detail {
namespace {
constexpr double pi = std::numbers::pi;
/** @brief Windowed globe viewer with a backend-supplied ground projection. */
class Globe final : public RendererIf, public CameraIf {
  public:
    /** @brief Bind a globe scene to a single-threaded viewer.
     * @param credit Host attribution callback.
     * @param surface Retained backend node.
     * @param project WGS84 to Earth-centered metres.
     * @param embedded Use the current external context instead of opening a window.
     */
    Globe(CreditSink credit, osg::ref_ptr<osg::Node> surface, Project project, bool embedded,
          bool modern_gl, std::function<bool(unsigned)> toggle,
          std::function<std::vector<NativeLayerState>()> layers,
          std::function<void(const MapCamera&, Viewport)> update, TerrainHooks elevation)
        : credit_(std::move(credit)), project_(project), embedded_(embedded), modern_gl_(modern_gl),
          toggle_(std::move(toggle)), layers_(std::move(layers)), update_(std::move(update)),
          elevation_(std::move(elevation)) {
        if (!credit_)
            throw std::invalid_argument("Missing globe credit sink");
        osg::ref_ptr<osg::Group> root = new osg::Group;
        root->addChild(surface.get());
        root->addChild(static_.get());
        root->addChild(lines_.get());
        root->addChild(boundary_lines_.get());
        root->addChild(marker_.get());
        marker_->setAutoRotateMode(osg::AutoTransform::ROTATE_TO_SCREEN);
        marker_->setAutoScaleToScreen(true);
        marker_->setCullingActive(false);
        // Interpolate in window space so the dash period stays in framebuffer pixels.
        dash_->addShader(new osg::Shader(osg::Shader::VERTEX, R"glsl(#version 130
            noperspective out float arc;
            void main() {
                arc = gl_MultiTexCoord0.x;
                gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;
                gl_FrontColor = gl_Color;
            }
        )glsl"));
        dash_->addShader(new osg::Shader(osg::Shader::FRAGMENT, R"glsl(#version 130
            noperspective in float arc;
            uniform vec2 dash;
            void main() {
                if (mod(arc, dash.x) >= dash.y) discard;
                gl_FragColor = gl_Color;
            }
        )glsl"));
        if (modern_gl_) {
            dash_->removeShader(dash_->getShader(1));
            dash_->removeShader(dash_->getShader(0));
            dash_->addShader(new osg::Shader(osg::Shader::VERTEX, R"glsl(#version 130
                in vec4 osg_Vertex;
                in vec4 osg_Color;
                in vec4 osg_MultiTexCoord0;
                uniform mat4 osg_ModelViewProjectionMatrix;
                noperspective out float arc;
                out vec4 strokeColor;
                void main() {
                    arc = osg_MultiTexCoord0.x;
                    strokeColor = osg_Color;
                    gl_Position = osg_ModelViewProjectionMatrix * osg_Vertex;
                }
            )glsl"));
            dash_->addShader(new osg::Shader(osg::Shader::FRAGMENT, R"glsl(#version 130
                noperspective in float arc;
                in vec4 strokeColor;
                uniform vec2 dash;
                out vec4 pixel;
                void main() {
                    if (mod(arc, dash.x) >= dash.y) discard;
                    pixel = strokeColor;
                }
            )glsl"));
            dash_->addBindAttribLocation("osg_Vertex", 0);
            dash_->addBindAttribLocation("osg_Color", 3);
            dash_->addBindAttribLocation("osg_MultiTexCoord0", 8);
        }
        viewer_.setThreadingModel(osgViewer::Viewer::SingleThreaded);
        viewer_.setSceneData(root.get());
        // OSG's default near/far ratio can move the near plane through nearby relief.
        viewer_.getCamera()->setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);
        viewer_.getCamera()->setClearColor({0.025f, 0.04f, 0.07f, 1});
    }
    /** @brief Stop native traversal and detach scene ownership before viewer destruction. */
    ~Globe() override {
        if (elevation_.cancel)
            elevation_.cancel();
        viewer_.setDone(true);
        viewer_.stopThreading();
        // Join OSG paging threads before releasing scene and callback ownership.
        if (auto* pager = viewer_.getDatabasePager()) {
            pager->setAcceptNewDatabaseRequests(false);
            pager->cancel();
            pager->clear();
        }
        if (auto* pager = viewer_.getImagePager()) {
            pager->cancel();
        }
        // Drop MapNode (which shuts down the terrain engine) while
        // stream resources and provider references are still alive.
        viewer_.setSceneData(nullptr);
        toggle_ = {};
        layers_ = {};
        update_ = {};
        elevation_ = {};
        credit_ = {};
    }

    std::optional<GlobeStatistics> globe_statistics() const noexcept override { return timings_; }

    RendererCapabilities capabilities() const noexcept override {
        return {.styled_boundaries = true,
                .desktop_gl = true,
                .overlay_primitives = true,
                .geography = true};
    }
    /** @brief Inspect retained geography support.
     * @param f Semantic paint group.
     * @return Supported channels.
     */
    StyleSupport style_support(MapFeature f) const noexcept override {
        return geographic_support(f);
    }
    CameraLimits limits() const noexcept override {
        return {0, 15, 1.4844222297453324, std::numbers::pi / 3, true};
    }
    std::vector<NativeLayerState> native_layers() const override {
        auto result = layers_ ? layers_() : std::vector<NativeLayerState>{};
        if (cached_boundaries_)
            result.push_back(
                {boundary_id, "Boundaries", boundary_lines_->getNodeMask() != 0, true});
        return result;
    }
    bool toggle_native_layer(unsigned index) override {
        if (index == boundary_id && cached_boundaries_) {
            boundary_lines_->setNodeMask(boundary_lines_->getNodeMask() ? 0u : ~0u);
            return true;
        }
        return toggle_ && toggle_(index);
    }
    std::optional<SurfaceReadout> surface_readout() const override { return readout_; }
    TerrainPresentation terrain_presentation() const override {
        return elevation_.state ? elevation_.state() : TerrainPresentation{};
    }
    bool set_elevation_visible(bool visible) override {
        auto current = terrain_presentation().elevation_visible;
        return current && (*current == visible || toggle_native_layer(0));
    }
    bool set_terrain_exaggeration(double scale) override {
        if (!elevation_.change || !std::isfinite(scale) || scale < 1 || scale > 10)
            return false;
        if (terrain_presentation().exaggeration != scale)
            elevation_.change(scale);
        return true;
    }
    CameraIf* camera() noexcept override { return this; }
    std::optional<FlightView> flight_view() const override { return flight_; }
    MapCamera view() const override { return pose_; }

  private:
    bool apply_flight(const FlightView& eye) override {
        flight_ = eye;
        return true;
    }
    bool apply_view(const MapCamera& pose) override {
        flight_.reset();
        pose_ = pose;
        return true;
    }

    double protect(GeographicPoint point, unsigned level, double altitude, double margin) {
        const auto ground =
            elevation_.sample ? elevation_.sample(point, level) : Surface{0.0, {}, 1};
        previous_floor_ = ground.floor(previous_floor_);
        const double lift = Surface::lift(previous_floor_, altitude, margin);
        readout_ = elevation_.sample
                       ? SurfaceReadout{altitude + lift, ground.mesh, ground.source, ground.scale}
                       : SurfaceReadout{altitude + lift, {}, {}, 1.0};
        return lift;
    }

    /** @brief Set view and projection matrices.
     * @param size Framebuffer dimensions in pixels.
     */
    void orient(Viewport size) {
        readout_.reset();
        if (flight_) {
            const auto& f = *flight_;
            const double lift = elevation_.sample ? protect(f.eye, 15, f.altitude_m, 20) : 0;
            if (!elevation_.sample)
                readout_ = SurfaceReadout{f.altitude_m, {}, {}, 1.0};
            const auto eye = project_(f.eye, f.altitude_m + lift);
            auto vertical = project_(f.eye, 100) - project_(f.eye, 0);
            vertical.normalize();
            const double lon = f.eye.longitude_rad;
            const osg::Vec3d east(-std::sin(lon), std::cos(lon), 0);
            const auto north = vertical ^ east;
            const auto ahead = north * std::cos(f.heading_rad) + east * std::sin(f.heading_rad);
            const auto direction = ahead * std::cos(f.pitch_rad) + vertical * std::sin(f.pitch_rad);
            const auto right = ahead ^ vertical;
            const auto up =
                (right ^ direction) * std::cos(f.roll_rad) + right * std::sin(f.roll_rad);
            auto* camera = viewer_.getCamera();
            camera->setViewMatrixAsLookAt(eye, eye + direction, up);
            camera->setProjectionMatrixAsPerspective(60, double(size.width_px) / size.height_px,
                                                     1.0, horizon(f.altitude_m + lift));
            return;
        }
        const auto level = static_cast<unsigned>(std::clamp(pose_.zoom_level, 0.0, 15.0));
        const auto target = elevation_.sample ? elevation_.sample(pose_.center, level) : Surface{};
        auto height = target.mesh;
        if (!height && target.source)
            height = *target.source * target.scale;
        // Do not drop the camera on a transient cache miss.
        if (height)
            terrain_height_ =
                *height > terrain_height_ ? *height : std::max(*height, terrain_height_ - 50.0);
        else if (!elevation_.sample)
            terrain_height_ = 0.0;
        const auto center = project_(pose_.center, terrain_height_);
        auto up = project_(pose_.center, 100) - project_(pose_.center, 0);
        up.normalize();
        auto east = osg::Vec3d(0, 0, 1) ^ up;
        east.normalize();
        const auto north = up ^ east;
        const auto forward =
            north * std::cos(pose_.bearing_rad) + east * std::sin(pose_.bearing_rad);
        const double pitch = pose_.pitch_rad;
        const double metres_per_px = ground_metres_per_pixel(pose_);
        const double range_m = size.height_px * metres_per_px / (2 * std::tan(pi / 8));
        auto eye = center + (up * std::cos(pitch) - forward * std::sin(pitch)) * range_m;
        // Convert ECEF eye to geodetic coordinates on WGS84.
        constexpr double a = 6378137.0, e2 = 0.0066943799901413165;
        const double p = std::hypot(eye.x(), eye.y());
        const double lon = std::atan2(eye.y(), eye.x());
        double lat = std::atan2(eye.z(), p * (1 - e2));
        for (int i = 0; i < 5; ++i) {
            const double sin_lat = std::sin(lat);
            const double n = a / std::sqrt(1 - e2 * sin_lat * sin_lat);
            lat = std::atan2(eye.z() + e2 * n * sin_lat, p);
        }
        const GeographicPoint eye_point{lon, lat};
        const auto base = project_(eye_point, 0);
        auto vertical = project_(eye_point, 100) - base;
        vertical.normalize();
        const double eye_height = (eye - base) * vertical;
        const double clearance = std::max(30.0, range_m * 0.02);
        const double lift = protect(eye_point, level, eye_height, clearance);
        eye += vertical * lift;
        auto* camera = viewer_.getCamera();
        camera->setViewMatrixAsLookAt(eye, center,
                                      forward * std::cos(pitch) + up * std::sin(pitch));
        camera->setProjectionMatrixAsPerspective(45, double(size.width_px) / size.height_px,
                                                 std::max(1.0, clearance * 0.2),
                                                 horizon(eye_height + lift));
    }

    /** @brief Build globe strokes or markers in render order.
     * @param style Resolved stroke paint.
     * @param paths Borrowed WGS84 lines.
     * @param overlay Optional dynamic vertices.
     * @param height_m Ellipsoid height in metres.
     * @param batch Static features sharing the stroke.
     */
    void draw(const BoundaryStyle& style, std::span<const Polyline> paths,
              std::span<const GeographicPoint> overlay = {}, double height_m = 0,
              std::span<const GeographicDraw> batch = {}, osg::Geode* target = nullptr) {
        const bool retained = !batch.empty();
        osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
        auto* vertices = new osg::Vec3Array;
        std::vector<osg::Vec3d> boundary_world;
        geometry->setVertexArray(vertices);
        if (target) {
            geometry->setUseDisplayList(false);
            geometry->setUseVertexBufferObjects(true);
        }
        osg::ref_ptr<osg::Vec2Array> arcs = new osg::Vec2Array;
        const auto* camera = viewer_.getCamera();
        const auto clip = camera->getViewMatrix() * camera->getProjectionMatrix();
        auto add = [&](std::span<const GeographicPoint> path) {
            std::optional<osg::Vec2d> last;
            double arc_px = 0;
            const int first = static_cast<int>(vertices->size());
            // Subdivide long chords so the ellipsoid does not hide the stroke.
            auto append = [&](GeographicPoint point) {
                const auto world = project_(point, height_m == 0 ? 5 : height_m);
                vertices->push_back(osg::Vec3(world.x(), world.y(), world.z()));
                if (target)
                    boundary_world.push_back(world);
                if (overlay.empty() && !retained) {
                    const auto pos = osg::Vec4d(world.x(), world.y(), world.z(), 1) * clip;
                    if (pos.w() > 0.001) {
                        osg::Vec2d screen(pos.x() / pos.w() * size_.width_px / 2,
                                          pos.y() / pos.w() * size_.height_px / 2);
                        if (last)
                            arc_px += (screen - *last).length();
                        last = screen;
                    } else {
                        arc_px = 0;
                        last.reset();
                    }
                    arcs->push_back(osg::Vec2(static_cast<float>(arc_px), 0));
                }
            };
            append(path.front());
            for (std::size_t i = 1; i < path.size(); ++i) {
                const auto a = path[i - 1], b = path[i];
                const double dx = mathforge::remainder_angle(b.longitude_rad - a.longitude_rad);
                const double dy = b.latitude_rad - a.latitude_rad;
                // Retained boundaries sit close to the ellipsoid. Shorter chords
                // reduce curvature-induced clipping without disabling depth tests.
                const double interval = target ? 0.0005 : 0.002;
                const int steps = std::max(1, int(std::ceil(std::hypot(dx, dy) / interval)));
                for (int j = 1; j < steps; ++j) {
                    const double t = double(j) / steps;
                    append({mathforge::remainder_angle(a.longitude_rad + t * dx),
                            a.latitude_rad + t * dy});
                }
                append(b);
            }
            geometry->addPrimitiveSet(
                new osg::DrawArrays(path.size() == 1 ? GL_POINTS : GL_LINE_STRIP, first,
                                    static_cast<int>(vertices->size()) - first));
        };
        for (const auto& command : batch)
            for (const auto& path : command.feature->paths)
                add(path);
        for (const auto& path : paths)
            add(path);
        if (!overlay.empty())
            add(overlay);
        auto* colors = new osg::Vec4Array;
        colors->push_back(osg::Vec4((style.rgb >> 16) / 255.f, ((style.rgb >> 8) & 255) / 255.f,
                                    (style.rgb & 255) / 255.f, style.opacity));
        geometry->setColorArray(colors, osg::Array::BIND_OVERALL);
        auto* state = geometry->getOrCreateStateSet();
        state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        state->setMode(GL_BLEND, osg::StateAttribute::ON);
        state->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
        state->setAttributeAndModes(new osg::Depth(osg::Depth::LEQUAL, 0, 1, false));
        state->setRenderBinDetails(next_bin_++, "RenderBin");
        if (retained || overlay.size() == 1)
            state->setAttributeAndModes(new osg::Point(style.width_px));
        if (overlay.size() != 1)
            state->setAttributeAndModes(new osg::LineWidth(style.width_px));
        if (overlay.empty() && !retained) {
            if (target)
                arcs->setDataVariance(osg::Object::DYNAMIC);
            geometry->setTexCoordArray(0, arcs.get());
            state->setAttributeAndModes(dash_.get(), osg::StateAttribute::ON);
            state->addUniform(
                new osg::Uniform("dash", osg::Vec2(style.dash_length_px, style.visible_px())));
        }
        if (target)
            boundary_world_.push_back(std::move(boundary_world));
        (target ? target : (retained ? static_.get() : lines_.get()))->addDrawable(geometry.get());
    }

    /** @brief Rebuild static drawables only when the retained scene or resolved presentation
     * changes.
     */
    void update_geography() {
        if (!geography_changed(pose_.zoom_level))
            return;
        static_->removeDrawables(0, static_->getNumDrawables());
        next_bin_ = 1;
        if (geography()) {
            const auto commands = geographic_draws(*geography(), theme(), pose_.zoom_level);
            for (std::size_t i = 0; i < commands.size();) {
                const auto& d = commands[i];
                if (std::holds_alternative<BuildingFeature>(d.feature->data)) {
                    building_mesh(*static_, project_, d, next_bin_++);
                    ++i;
                    continue;
                }
                std::size_t end = i + 1;
                while (end < commands.size() && commands[end].rgb == d.rgb &&
                       commands[end].opacity == d.opacity && commands[end].width_px == d.width_px &&
                       !std::holds_alternative<BuildingFeature>(commands[end].feature->data))
                    ++end;
                draw({d.rgb, d.opacity, d.width_px, 0, 0xffff}, {}, {}, 0,
                     {commands.data() + i, end - i});
                i = end;
            }
        }
        overlay_bin_ = std::max(10, next_bin_);
        geography_applied(pose_.zoom_level);
    }

    /** @brief Place the textured marker in the current render bin.
     * @param p Borrowed vehicle pose and display size.
     */
    void draw_vehicle(const OverlayPrimitive& p) {
        if (!texture_) {
            osg::ref_ptr<osg::Image> image = new osg::Image;
            image->allocateImage(vehicle_icon_size_px, vehicle_icon_size_px, 1, GL_RGBA,
                                 GL_UNSIGNED_BYTE);
            const auto& pixels = vehicle_pixels();
            std::copy(pixels.begin(), pixels.end(), image->data());
            image->flipVertical();
            texture_ = new osg::Texture2D(image.get());
            texture_->setFilter(osg::Texture::MIN_FILTER, osg::Texture::LINEAR);
        }
        marker_->setPosition(project_(p.vertices.front(), 5));
        const double rotation =
            (flight_ ? flight_->heading_rad : pose_.bearing_rad) - *p.vehicle_heading_rad;
        const float x = static_cast<float>(p.size_px * std::cos(rotation));
        const float y = static_cast<float>(p.size_px * std::sin(rotation));
        const osg::Vec3 right(x, y, 0), up(-y, x, 0);
        osg::ref_ptr<osg::Geode> icon = new osg::Geode;
        icon->addDrawable(osg::createTexturedQuadGeometry((right + up) * -0.5f, right, up));
        auto* state = icon->getOrCreateStateSet();
        state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
        state->setTextureAttributeAndModes(0, texture_.get(), osg::StateAttribute::ON);
        state->setAttributeAndModes(new osg::BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA),
                                    osg::StateAttribute::ON);
        state->setAttributeAndModes(new osg::Depth(osg::Depth::LEQUAL, 0, 1, false));
        state->setRenderBinDetails(next_bin_++, "RenderBin");
        marker_->addChild(icon.get());
    }

    bool submit_frame(Viewport size, const BoundarySnapshot* boundaries,
                      std::span<const OverlayPrimitive> primitives,
                      std::size_t boundary_index) override {
        if (size.width_px > 16384 || size.height_px > 16384 || viewer_.done())
            return false;
        if (!viewer_.isRealized()) {
            if (embedded_)
                viewer_.setUpViewerAsEmbeddedInWindow(0, 0, size.width_px, size.height_px);
            else
                viewer_.setUpViewInWindow(0, 0, size.width_px, size.height_px);
            if (modern_gl_) {
                auto* gc = viewer_.getCamera()->getGraphicsContext();
                if (!gc || !gc->getState())
                    return false;
                gc->getState()->setUseVertexAttributeAliasing(true);
                gc->getState()->setUseModelViewAndProjectionUniforms(true);
            }
            viewer_.realize();
            if (!viewer_.isRealized())
                return false;
            diagnostic_.enable(viewer_);
            size_ = size;
        }
        if (size.width_px != size_.width_px || size.height_px != size_.height_px)
            return false;
        using Clock = std::chrono::steady_clock;
        auto stage = Clock::now();
        const auto measure = [&](double& total) {
            const auto now = Clock::now();
            total += std::chrono::duration<double>(now - stage).count();
            stage = now;
        };
        if (update_) {
            auto view = pose_;
            if (flight_) {
                view.center = flight_->eye;
                view.bearing_rad = flight_->heading_rad;
            }
            update_(view, size);
        }
        measure(timings_.camera_s);
        viewer_.advance();
        viewer_.eventTraversal();
        viewer_.updateTraversal();
        measure(timings_.traversal_s);
        // Sample after pager merges, before cull and draw.
        orient(size);
        measure(timings_.camera_s);
        update_geography();
        measure(timings_.geography_s);
        const auto view = viewer_.getCamera()->getViewMatrix();
        const auto projection = viewer_.getCamera()->getProjectionMatrix();
        const bool same_boundaries = boundaries == cached_boundaries_.get();
        if (boundaries && same_boundaries)
            ++timings_.boundary_hits;
        if (!same_boundaries) {
            boundary_world_.clear();
            boundary_lines_->removeDrawables(0, boundary_lines_->getNumDrawables());
            if (boundaries) {
                ++timings_.boundary_rebuilds;
                next_bin_ = overlay_bin_;
                for (const auto& region : boundaries->regions)
                    draw(boundary_style(region.kind, region.emphasized), region.paths, {}, 0, {},
                         boundary_lines_.get());
                cached_boundaries_ = submitted_boundaries();
                cached_view_ = view;
                cached_projection_ = projection;
            } else {
                cached_boundaries_.reset();
            }
        }
        if (boundaries && same_boundaries &&
            (cached_view_ != view || cached_projection_ != projection)) {
            ++timings_.dash_updates;
            const auto clip = view * projection;
            for (unsigned k = 0; k < boundary_lines_->getNumDrawables(); ++k) {
                auto* geometry = static_cast<osg::Geometry*>(boundary_lines_->getDrawable(k));
                auto* arcs = static_cast<osg::Vec2Array*>(geometry->getTexCoordArray(0));
                const auto& world = boundary_world_[k];
                for (unsigned p = 0; p < geometry->getNumPrimitiveSets(); ++p) {
                    const auto* range =
                        static_cast<const osg::DrawArrays*>(geometry->getPrimitiveSet(p));
                    std::optional<osg::Vec2d> last;
                    double arc = 0;
                    for (int n = range->getFirst(); n < range->getFirst() + range->getCount();
                         ++n) {
                        const auto& w = world[n];
                        const auto pos = osg::Vec4d(w.x(), w.y(), w.z(), 1) * clip;
                        if (pos.w() > 0.001) {
                            const osg::Vec2d screen(pos.x() / pos.w() * size_.width_px / 2,
                                                    pos.y() / pos.w() * size_.height_px / 2);
                            if (last)
                                arc += (screen - *last).length();
                            last = screen;
                        } else {
                            arc = 0;
                            last.reset();
                        }
                        (*arcs)[n].set(static_cast<float>(arc), 0);
                    }
                }
                // Only the screen-space dash coordinates changed. Keep the
                // retained vertex and primitive buffers intact.
                arcs->dirty();
            }
            cached_view_ = view;
            cached_projection_ = projection;
        }
        measure(timings_.boundary_s);
        lines_->removeDrawables(0, lines_->getNumDrawables());
        marker_->removeChildren(0, marker_->getNumChildren());
        next_bin_ = overlay_bin_;
        for (std::size_t i = 0; i <= primitives.size(); ++i) {
            if (boundaries && i == boundary_index) {
                for (unsigned k = 0; k < boundary_lines_->getNumDrawables(); ++k) {
                    auto* state = boundary_lines_->getDrawable(k)->getOrCreateStateSet();
                    if (state->getBinNumber() != next_bin_)
                        state->setRenderBinDetails(next_bin_, "RenderBin");
                    ++next_bin_;
                }
            }
            if (i == primitives.size())
                break;
            const auto& p = primitives[i];
            if (p.vehicle_heading_rad)
                draw_vehicle(p);
            else
                draw({p.rgb, p.opacity, p.size_px, 0, 0xffff}, {}, p.vertices, p.height_m);
        }
        credit_(credits(boundaries));
        measure(timings_.overlay_s);
        diagnostic_.before_draw();
        viewer_.renderingTraversals();
        diagnostic_.after_draw(viewer_);
        measure(timings_.traversal_s);
        ++timings_.frames;
        return true;
    }

    osg::ref_ptr<osg::Program> dash_ = new osg::Program;
    int next_bin_ = 10,
        overlay_bin_ = 10; ///< Next draw bin and first bin reserved for dynamic overlays.
    osg::ref_ptr<osg::Geode> static_ =
        new osg::Geode; ///< Retained geography drawables shared across frames.
    CreditSink credit_;
    Project project_;
    bool embedded_;
    bool modern_gl_;
    std::function<bool(unsigned)> toggle_;
    std::function<std::vector<NativeLayerState>()> layers_;
    std::function<void(const MapCamera&, Viewport)> update_;
    TerrainHooks elevation_;
    static constexpr unsigned boundary_id = ~0u;
    std::optional<SurfaceReadout> readout_;
    double previous_floor_ = 0;
    double terrain_height_ = 0;
    std::optional<FlightView> flight_;
    MapCamera pose_{{}, 1, 0, 0};
    Viewport size_{};
    osg::ref_ptr<osg::Geode> lines_ = new osg::Geode;
    osg::ref_ptr<osg::AutoTransform> marker_ = new osg::AutoTransform;
    osg::ref_ptr<osg::Texture2D> texture_;
    std::shared_ptr<const BoundarySnapshot> cached_boundaries_;
    osg::Matrixd cached_view_, cached_projection_;
    osg::ref_ptr<osg::Geode> boundary_lines_ = new osg::Geode;
    std::vector<std::vector<osg::Vec3d>> boundary_world_;
    GlobeStatistics timings_; ///< Cumulative native stage measurements.
    osgViewer::Viewer viewer_;
    GlobeStats diagnostic_;
};
} // namespace
std::unique_ptr<RendererIf> globe(CreditSink credit, osg::ref_ptr<osg::Node> surface,
                                  Project project, bool embedded, bool modern_gl,
                                  std::function<bool(unsigned)> toggle,
                                  std::function<std::vector<NativeLayerState>()> layers,
                                  std::function<void(const MapCamera&, Viewport)> update,
                                  TerrainHooks elevation) {
    return std::make_unique<Globe>(std::move(credit), surface, project, embedded, modern_gl,
                                   std::move(toggle), std::move(layers), std::move(update),
                                   std::move(elevation));
}
} // namespace earthforge::detail
