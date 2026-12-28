// SPDX-License-Identifier: MIT
#include "asset_paths.hpp"
#include "layer_panel.hpp"
#include "scenario.hpp"
#include "theme_editor.hpp"
#include <type_traits>
#ifdef EARTHFORGE_VECTOR_PACK
#include "feature_stream.hpp"
#ifdef EARTHFORGE_OSGEARTH
#include "../../src/backends/osgearth/road_archive.hpp"
#endif
#endif
#include "earthforge/backends/native.hpp"
#ifdef EARTHFORGE_OSGEARTH
#include "../../src/backends/osgearth/asset_view.hpp"
#endif
#include "earthforge/camera/camera_controls.hpp"
#include "earthforge/camera/gesture.hpp"
#include "earthforge/camera/flight_camera.hpp"
#ifndef EARTHFORGE_MATHFORGE
#include "earthforge/camera/navigation_runtime.hpp"
#endif
#include "earthforge/datasets/geojson_boundary_provider.hpp"
#include "earthforge/datasets/map_pack.hpp"
#include "earthforge/layers/presentation.hpp"
#include "earthforge/scene/entity_adapters.hpp"
#include "earthforge/scene/scene.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <sys/resource.h>
#include <thread>
#include <utility>

namespace {
using namespace earthforge;
using Clock = std::chrono::steady_clock;

/** @brief Launch settings shared across the three native engines. */
struct Options {
    std::string backend, scenario;                  ///< Engine and optional offline paths.
    std::string boundaries = EARTHFORGE_BOUNDARIES; ///< Directory of attributed GeoJSON files.
    std::string earth_scene;
    std::string raster_url, raster_next_url; ///< Optional diagnostic XYZ imagery frames.
    double terrain_exaggeration = 1.0;            ///< Visual elevation multiplier.
    bool relative_terrain = false;                ///< Explicit approximate visual relief.
    bool enable_terrain = false;                  ///< Enable strict installed elevation.
    std::string memory_profile_name = "balanced"; ///< Stream resource policy.
    std::string asset_root;                       ///< Installed imagery catalog root.
    bool explore = false;
    bool relative_playback = false;
    bool latitude_set = false, longitude_set = false;
    double latitude = 42.8, longitude = -83.0, zoom = 2;
    bool initial_camera = false;
    std::string pack;         ///< Optional complete ORC map-builder output directory.
    Viewport size{1280, 720}; ///< Fixed drawable dimensions in pixels.
    unsigned seconds = 0;     ///< Wall-clock benchmark duration.
    unsigned vehicle_hz = 20, aircraft_hz = 5,
             trail_hz = 2;        ///< Recorded telemetry and trail sample rates.
    unsigned stress_entities = 0; ///< Maximum synthetic traffic inventory.
    std::string archive, dataset, revision, road_credit, road_bounds;
    bool print_archive = false;
    bool native_roads = false; ///< Use the regional osgEarth feature layer.
    bool shared = false;          ///< Stream shared feature tiles.
    bool editor = false;          ///< Enable keyboard styling.
    bool benchmark = false;       ///< Emit aggregate timing report.
    unsigned frames = 0;          ///< Zero keeps the window open until quit.
    bool fit_display = false;     ///< Fit the requested aspect ratio to the usable display.
    bool pixel_probe = false;     ///< Report first-frame RGB/alpha samples before presentation.
    bool linear_window = false;   ///< Diagnostic: disable automatic sRGB writes when supported.
    bool input_debug = false;     ///< Log input event types and gesture delivery.
    bool touch_controls = false;  ///< Optional in-window touch controls.
    bool gpu_window = false;      ///< Experimental direct MapLibre presentation.
    bool software = false;        ///< Request Mesa software rendering.
};

unsigned positive(std::string_view text) {
    unsigned value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value == 0)
        throw std::invalid_argument("Expected a positive integer");
    return value;
}

Options parse(int argc, char** argv) {
    Options options;
    bool installed_pack = false, width_set = false, height_set = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view key(argv[i]);
        if (key == "--fit-display" || key == "--fixed-size") {
            options.fit_display = key == "--fit-display";
            continue;
        }
        if (key == "--terrain" || key == "--terrain-relative") {
            options.relative_terrain = key == "--terrain-relative";
            options.enable_terrain = true;
            continue;
        }
        if (key == "--relative-scenario") {
            options.relative_playback = true;
            continue;
        }
        if (key == "--explore") {
            options.explore = true;
            continue;
        }
        if (key == "--installed-map-pack") {
            installed_pack = true;
            continue;
        }
        if (key == "--native-roads" || key == "--print-road-archive") {
            options.print_archive |= key == "--print-road-archive";
            options.native_roads = true;
            continue;
        }
        if (key == "--shared-geography") {
#ifdef EARTHFORGE_VECTOR_PACK
            options.shared = true;
            continue;
#else
            throw std::invalid_argument("Shared geography requires EARTHFORGE_ENABLE_VECTOR_PACK");
#endif
        }
        if (key == "--theme-editor") {
            options.editor = true;
            continue;
        }
        if (key == "--pixel-probe") {
            options.pixel_probe = true;
            continue;
        }
        if (key == "--linear-window") {
            options.linear_window = true;
            continue;
        }
        if (key == "--input-debug") {
            options.input_debug = true;
            continue;
        }
        if (key == "--touch-controls") {
            options.touch_controls = true;
            continue;
        }
        if (key == "--gpu-window") {
            options.gpu_window = true;
            continue;
        }
        if (key == "--benchmark") {
            options.benchmark = true;
            continue;
        }
        if (key == "--software") {
            options.software = true;
            continue;
        }
        if (++i == argc)
            throw std::invalid_argument("Missing option value");
        if ((key == "--asset-root" || key == "--road-archive" || key == "--map-pack") &&
            !*argv[i])
            throw std::invalid_argument(std::string(key) + " requires a nonempty path");
        if (key == "--backend")
            options.backend = argv[i];
        else if (key == "--raster-url")
            options.raster_url = argv[i];
        else if (key == "--raster-next-url")
            options.raster_next_url = argv[i];
        else if (key == "--terrain-exaggeration") {
            std::size_t used = 0;
            const std::string value = argv[i];
            options.terrain_exaggeration = std::stod(value, &used);
            if (used != value.size() || !std::isfinite(options.terrain_exaggeration) ||
                options.terrain_exaggeration < 1 || options.terrain_exaggeration > 10)
                throw std::invalid_argument("Terrain exaggeration must be between 1 and 10");
            options.enable_terrain = true;
        } else if (key == "--scenario")
            options.scenario = argv[i];
        else if (key == "--latitude" || key == "--longitude" || key == "--zoom") {
            std::size_t used = 0;
            const std::string value = argv[i];
            const double number = std::stod(value, &used);
            if (used != value.size() || !std::isfinite(number))
                throw std::invalid_argument("Invalid camera coordinate");
            options.initial_camera = true;
            if (key == "--latitude") {
                options.latitude = number;
                options.latitude_set = true;
            }
            if (key == "--longitude") {
                options.longitude = number;
                options.longitude_set = true;
            }
            if (key == "--zoom")
                options.zoom = number;
        } else if (key == "--earth-scene")
            options.earth_scene = argv[i];
        else if (key == "--memory-profile")
            options.memory_profile_name = argv[i];
        else if (key == "--asset-root")
            options.asset_root = argv[i];
        else if (key == "--road-archive")
            options.archive = argv[i];
        else if (key == "--road-dataset")
            options.dataset = argv[i];
        else if (key == "--road-revision")
            options.revision = argv[i];
        else if (key == "--road-credit")
            options.road_credit = argv[i];
        else if (key == "--road-bounds")
            options.road_bounds = argv[i];
        else if (key == "--map-pack")
            options.pack = argv[i];
        else if (key == "--boundaries")
            options.boundaries = argv[i];
        else if (key == "--width") {
            options.size.width_px = positive(argv[i]);
            width_set = true;
        } else if (key == "--height") {
            options.size.height_px = positive(argv[i]);
            height_set = true;
        } else if (key == "--seconds")
            options.seconds = positive(argv[i]);
        else if (key == "--stress-aircraft" || key == "--stress-entities")
            options.stress_entities = positive(argv[i]);
        else if (key == "--vehicle-hz" || key == "--lead-hz")
            options.vehicle_hz = positive(argv[i]);
        else if (key == "--aircraft-hz" || key == "--relay-hz")
            options.aircraft_hz = positive(argv[i]);
        else if (key == "--trail-hz")
            options.trail_hz = positive(argv[i]);
        else if (key == "--frames")
            options.frames = positive(argv[i]);
        else
            throw std::invalid_argument("Unknown option " + std::string(key));
    }
    auto dimension = [](const char* key, bool supplied, unsigned fallback) {
        const auto* value = std::getenv(key);
        if (supplied || !value)
            return fallback;
        try {
            return positive(value);
        } catch (const std::invalid_argument&) {
            throw std::invalid_argument(std::string(key) + " requires a positive pixel count");
        }
    };
    options.size.width_px = dimension("EARTHFORGE_WIDTH", width_set, options.size.width_px);
    options.size.height_px = dimension("EARTHFORGE_HEIGHT", height_set, options.size.height_px);
    const viewer::AssetEnvironment env;
    if (installed_pack && options.backend != "maplibre")
        throw std::invalid_argument("--installed-map-pack requires MapLibre");
    const auto* pack_env = installed_pack && options.asset_root.empty()
                               ? std::getenv("EARTHFORGE_MAP_PACK")
                               : nullptr;
    if (!options.pack.empty() || pack_env) {
        viewer::AssetPath pack = options.pack.empty()
                                     ? viewer::AssetPath{pack_env, "EARTHFORGE_MAP_PACK"}
                                     : viewer::AssetPath{options.pack, "--map-pack"};
        std::error_code error;
        if (!std::filesystem::is_directory(pack.path, error))
            throw std::invalid_argument(pack.source + " requires a pack directory: " +
                                        pack.path.string());
        pack.path = std::filesystem::absolute(pack.path);
        options.pack = pack.report("map_pack");
    } else if (options.backend == "maplibre" &&
               (installed_pack || !options.asset_root.empty() || env.root)) {
        const auto root = viewer::asset_root(options.asset_root, env);
        if (root.path.empty())
            throw std::invalid_argument("Set EARTHFORGE_ASSET_ROOT or supply --map-pack");
        options.pack = root.report("map_pack");
        options.asset_root.clear();
    }
    if (options.backend == "osgearth" && options.earth_scene.empty()) {
        const auto root = viewer::asset_root(options.asset_root, env);
        options.asset_root = root.report("asset_root");
        if (options.native_roads && options.pack.empty())
            options.archive = viewer::road_archive(options.archive, env, root).report("road_archive");
    }
    if (options.vehicle_hz > 60 || options.aircraft_hz > 60 || options.trail_hz > 60)
        throw std::invalid_argument("Telemetry rates must be 1 through 60 Hz");
    if (options.size.width_px > 16384 || options.size.height_px > 16384)
        throw std::invalid_argument("Maximum dimension is 16384 pixels");
    if (options.stress_entities > 5000 || options.seconds > 300 ||
        (options.benchmark && (!options.frames && !options.seconds)) ||
        (options.benchmark && options.frames > 18000))
        throw std::invalid_argument("Benchmark requires bounded frames or seconds; maximum 5000 "
                                    "entities, 300 seconds or 18000 frames");
    if (options.native_roads && (options.backend != "osgearth" || !options.earth_scene.empty() ||
                                 options.pack.empty() == options.archive.empty() || options.shared))
        throw std::invalid_argument("Native roads need osgEarth and exactly one map pack or archive");
    if ((!options.archive.empty() && !options.native_roads) ||
        (options.archive.empty() && (!options.dataset.empty() || !options.revision.empty() ||
                                    !options.road_credit.empty() || !options.road_bounds.empty())))
        throw std::invalid_argument("Road archive options require --native-roads --road-archive");
    if (options.enable_terrain && options.asset_root.empty())
        throw std::invalid_argument("--terrain requires --asset-root");
    (void)earthforge::memory_profile(options.memory_profile_name);
    if (options.memory_profile_name != "balanced" && options.asset_root.empty())
        throw std::invalid_argument("--memory-profile requires --asset-root");
    if (!options.asset_root.empty() &&
        (options.backend != "osgearth" || !options.earth_scene.empty()))
        throw std::invalid_argument("--asset-root requires osgearth without --earth-scene");
    if (!options.earth_scene.empty() && options.backend != "osgearth")
        throw std::invalid_argument("--earth-scene requires osgearth");
    if (std::abs(options.latitude) > 85 || std::abs(options.longitude) > 180 || options.zoom < 0 ||
        options.zoom > 22)
        throw std::invalid_argument("Initial camera outside geographic limits");
    if (options.relative_playback && (options.explore || !options.scenario.empty() ||
                                      !options.latitude_set || !options.longitude_set))
        throw std::invalid_argument("Relative scenario requires coordinates and exclusive playback");
    if (options.explore && (!options.scenario.empty() || options.stress_entities))
        throw std::invalid_argument("Exploration cannot use playback or stress entities");
    if (options.gpu_window && options.backend != "maplibre")
        throw std::invalid_argument("--gpu-window requires maplibre");
    return options;
}

std::vector<RecordedFrame> populate(Scene& scene, const Options& options) {
    {
        constexpr auto kind = DatasetKind::boundaries;
        Catalog files(
            options.boundaries,
            {{"states", "U.S. Census Bureau 2024", kind, "us_state_boundaries.geojson"},
             {"countries", "Natural Earth 5.1.2", kind, "world_country_boundaries.geojson"},
             {"provinces", "Natural Earth 5.1.2", kind,
              "ca_province_territory_boundaries.geojson"}});
        GeoJsonBoundaryProvider provider(
            read_boundary_documents(files, "states", "countries", "provinces"));
        scene.load_boundaries(provider);
    }
    std::vector<RecordedFrame> frames;
    if (options.explore)
        return frames;
    if (options.relative_playback) {
        constexpr double radians = std::numbers::pi / 180;
        frames = relative_scenario({options.longitude * radians, options.latitude * radians});
    } else if (options.scenario.empty()) {
        for (int i = 0; i < 1800; ++i) {
            RecordedFrame sample{};
            const double t = i / 60.0;
            sample.vehicle = {{-1.8171 + t * 0.000007, 0.8549}, std::numbers::pi / 2};
            auto& plane = sample.plane;
            plane.icao = "ABC123";
            plane.position = {-1.8174 + t * 0.00003, 0.855};
            plane.heading_rad = plane.course_rad = std::numbers::pi / 2;
            plane.pitch_rad = plane.roll_rad = 0;
            plane.altitude = AircraftAltitude{1200, AltitudeReference::ellipsoid};
            frames.push_back(sample);
        }
    } else {
        std::ifstream file(options.scenario);
        frames = read_scenario(file);
    }
    Route route;
    for (const auto& frame : frames) {
        if (route.points.empty() || route.points.back() != frame.vehicle.position)
            route.points.push_back(frame.vehicle.position);
    }
    if (route.points.size() > 1) {
        route.destination = route.points.back();
        scene.overlays().update_route(std::move(route));
    }
    return frames;
}

void require_sdl(bool success) {
    if (!success)
        throw std::runtime_error(SDL_GetError());
}

std::unique_ptr<RendererIf> renderer_for(const std::string& name, const std::string& style,
                                         CreditSink credit, ImageSink image,
                                         std::optional<MapWindow> window, const Options& options,
                                         [[maybe_unused]] const MapPack& pack) {
    const auto& earth_scene = options.earth_scene;
#ifdef EARTHFORGE_MAPLIBRE
    if (name == "maplibre")
        return window ? make_maplibre_window(credit, std::move(*window), style)
                      : make_maplibre(credit, image, style);
#endif
#ifdef EARTHFORGE_OSGEARTH
    if (name == "osgearth" && (!options.asset_root.empty() || options.native_roads))
        return earthforge::detail::asset_view(
            credit, options.asset_root, options.latitude, options.longitude, options.zoom, true,
            earthforge::memory_profile(options.memory_profile_name), options.enable_terrain, {},
            options.terrain_exaggeration, options.relative_terrain,
            options.native_roads ? &pack : nullptr);
    if (name == "osgearth")
        return earth_scene.empty() ? make_osgearth(credit, true)
                                   : make_osgearth_scene(credit, earth_scene, true);
#endif
#ifdef EARTHFORGE_CESIUM
    if (name == "cesium")
        return make_cesium_native(credit, true);
#endif
    (void)earth_scene;
    (void)window;
    (void)style;
    (void)credit;
    (void)image;
    throw std::invalid_argument("Unknown or disabled backend: " + name);
}

/** @brief Event state shared by map and globe surfaces. */
// Shared drawing and hit-test geometry, in top-left drawable pixels.
std::array<SDL_Rect, 9> control_rects(Viewport size, bool explore) {
    const int height = std::min(48, int(size.height_px) / 11);
    const int width = std::min(128, int(size.width_px) / 4);
    const int gap = std::max(1, height / 8);
    std::array<SDL_Rect, 9> result{};
    for (int i = 0; i < 9; ++i)
        result[i] = {int(size.width_px) - width - gap,
                     gap + (i - int(explore && i > 2)) * (height + gap), width,
                     explore && i == 2 ? 0 : height};
    return result;
}
template <class Fill> void paint_controls(Viewport size, Fill fill, bool explore) {
    constexpr const char* labels[] = {"+  Zoom in", "-  Zoom out", "Follow", "^  North",
                                      "Top view",   "3D view",     "Reset",  "=  Layers", "Exit"};
    const auto rects = control_rects(size, explore);
    for (int i = 0; i < 9; ++i) {
        const auto r = rects[i];
        if (r.w < 20 || r.h < 20)
            continue;
        fill(r, 48, 80, 115);
        fill(SDL_Rect{r.x + 1, r.y + 1, r.w - 2, r.h - 2}, 15, 22, 32);
        paint_panel_text(labels[i], r.x + 8, r.y + (r.h - 14) / 2, r.x + r.w - 4, fill);
    }
}
// Resolve GL through SDL so the viewer does not acquire a new link dependency.
// Diagnostic only: sample matching top-left pixel coordinates in both paths.
void probe_pixels(Viewport size, const unsigned char* rgba, bool bottom_up, const char* label) {
    std::array<double, 4> sums{};
    const auto count = std::size_t(size.width_px) * size.height_px;
    for (std::size_t i = 0; i < count; ++i)
        for (int c = 0; c < 4; ++c)
            sums[c] += rgba[4 * i + c];
    std::cerr << "EarthForge pixel probe " << label << " mean_rgba=";
    for (double value : sums)
        std::cerr << value / count << ' ';
    std::cerr << '\n';
    for (unsigned y : {1u, 3u, 5u, 7u})
        for (unsigned x : {1u, 3u, 5u, 7u}) {
            const auto px = size.width_px * x / 8, py = size.height_px * y / 8;
            const auto row = bottom_up ? size.height_px - 1 - py : py;
            const auto* pixel = rgba + 4 * (std::size_t(row) * size.width_px + px);
            std::cerr << "pixel " << px << ',' << py << " rgba=" << int(pixel[0]) << ','
                      << int(pixel[1]) << ',' << int(pixel[2]) << ',' << int(pixel[3]) << '\n';
        }
}
void probe_gpu(Viewport size) {
    using Query = void (*)(unsigned, int*);
    using Bind = void (*)(unsigned, unsigned);
    using Read = void (*)(int, int, int, int, unsigned, unsigned, void*);
    using Error = unsigned (*)();
    auto query = reinterpret_cast<Query>(SDL_GL_GetProcAddress("glGetIntegerv"));
    auto bind = reinterpret_cast<Bind>(SDL_GL_GetProcAddress("glBindFramebuffer"));
    auto read = reinterpret_cast<Read>(SDL_GL_GetProcAddress("glReadPixels"));
    auto error = reinterpret_cast<Error>(SDL_GL_GetProcAddress("glGetError"));
    if (!query || !bind || !read || !error)
        throw std::runtime_error("Missing pixel probe GL functions");
    std::vector<unsigned char> pixels(4ULL * size.width_px * size.height_px);
    int old = 0;
    query(0x8CAA, &old); // GL_READ_FRAMEBUFFER_BINDING
    bind(0x8CA8, 0);     // GL_READ_FRAMEBUFFER
    read(0, 0, size.width_px, size.height_px, 0x1908, 0x1401, pixels.data());
    const auto status = error();
    bind(0x8CA8, static_cast<unsigned>(old));
    if (status)
        throw std::runtime_error("GPU pixel probe GL error " + std::to_string(status));
    probe_pixels(size, pixels.data(), true, "gpu");
}
void paint_gpu(Viewport size, bool controls, const LayerPanel* panel, bool explore,
               std::array<std::string, 3> readout = {}) {
    using Enum = unsigned int;
    using Bool = unsigned char;
    auto get = [](const char* name) {
        auto* p = SDL_GL_GetProcAddress(name);
        if (!p)
            throw std::runtime_error(std::string("Missing GL function: ") + name);
        return p;
    };
    auto integer = reinterpret_cast<void (*)(Enum, int*)>(get("glGetIntegerv"));
    auto boolean = reinterpret_cast<void (*)(Enum, Bool*)>(get("glGetBooleanv"));
    auto floating = reinterpret_cast<void (*)(Enum, float*)>(get("glGetFloatv"));
    auto enabled = reinterpret_cast<Bool (*)(Enum)>(get("glIsEnabled"));
    auto enable = reinterpret_cast<void (*)(Enum)>(get("glEnable"));
    auto disable = reinterpret_cast<void (*)(Enum)>(get("glDisable"));
    auto mask = reinterpret_cast<void (*)(Bool, Bool, Bool, Bool)>(get("glColorMask"));
    auto color = reinterpret_cast<void (*)(float, float, float, float)>(get("glClearColor"));
    auto scissor = reinterpret_cast<void (*)(int, int, int, int)>(get("glScissor"));
    auto clear = reinterpret_cast<void (*)(Enum)>(get("glClear"));
    auto bind = reinterpret_cast<void (*)(Enum, unsigned)>(get("glBindFramebuffer"));
    constexpr Enum scissor_test = 0x0C11, color_buffer = 0x4000, draw_framebuffer = 0x8CA9;
    int old_box[4], old_fb;
    Bool old_mask[4];
    float old_color[4];
    integer(0x0C10, old_box);
    integer(0x8CA6, &old_fb);
    boolean(0x0C23, old_mask);
    floating(0x0C22, old_color);
    const bool was_scissor = enabled(scissor_test);
    bind(draw_framebuffer, 0);
    // Preserve RGB and force opaque alpha for X11 compositing.
    disable(scissor_test);
    mask(0, 0, 0, 1);
    color(0, 0, 0, 1);
    clear(color_buffer);
    if (controls || (panel && panel->open) || !readout.front().empty()) {
        enable(scissor_test);
        mask(1, 1, 1, 1);
#ifdef EARTHFORGE_UI_FREETYPE
        LabelBlitter labels;
#endif
        const auto fill = [&](SDL_Rect r, const auto& red, int green = 0, int blue = 0) {
            scissor(r.x, int(size.height_px) - r.y - r.h, r.w, r.h);
#ifdef EARTHFORGE_UI_FREETYPE
            if constexpr (std::is_same_v<std::decay_t<decltype(red)>, Label>) {
                labels.draw(r, int(size.height_px), red);
            } else
#endif
            {
                color(red / 255.f, green / 255.f, blue / 255.f, 1);
                clear(color_buffer);
            }
        };
        if (controls)
            paint_controls(size, fill, explore);
        if (panel)
            panel->paint(size, fill);
        if (!readout.front().empty()) {
            const int width = int(size.width_px);
            const bool compact = width < 1080;
            const int height = compact ? 62 : 34;
            const int y = int(size.height_px) - height;
            fill(SDL_Rect{0, y, width, height}, 18, 28, 40);
            paint_panel_text(readout[0], 8, y + 10, 380, fill);
            paint_panel_text(readout[1], 380, y + 10, 740, fill);
            paint_panel_text(readout[2], compact ? 8 : 740, y + (compact ? 38 : 10), width - 4,
                             fill);
        }
    }
    color(old_color[0], old_color[1], old_color[2], old_color[3]);
    mask(old_mask[0], old_mask[1], old_mask[2], old_mask[3]);
    scissor(old_box[0], old_box[1], old_box[2], old_box[3]);
    if (was_scissor)
        enable(scissor_test);
    else
        disable(scissor_test);
    bind(draw_framebuffer, static_cast<unsigned>(old_fb));
}

/** @brief Route viewer gestures to the current camera mode.
 */
struct Controls {
    CameraIf& camera;                 ///< Borrowed until the renderer is destroyed.
    CameraControls ground;            ///< Shared navigation controller.
    std::optional<FlightMode> flight; ///< Active free-eye tracking mode.
    std::map<std::pair<SDL_TouchID, SDL_FingerID>, std::pair<double, double>>
        fingers;                                ///< Active contact positions by device and finger.
    bool input_debug = false;                   ///< Log viewer gestures.
    bool embedded = false, button_drag = false; ///< Embedded controls and active mouse capture.
    std::set<std::pair<SDL_TouchID, SDL_FingerID>>
        button_fingers; ///< Contacts consumed by viewer buttons.
    bool explore = false;
    std::optional<decltype(camera.view())> initial_view;
    RendererIf* renderer = nullptr; ///< Borrowed presentation contract.
    int window_width = 0, window_height = 0;
    LayerPanel* panel = nullptr; ///< Borrowed frontend panel.
    bool exit_requested = false; ///< Exit through the normal viewer teardown.

    void choose_layer() {
        if (!renderer || !panel)
            return;
        panel->open = !panel->open;
        panel->page = 0;
        if (panel->open)
            panel->refresh(*renderer, camera.view().zoom_level);
    }
    std::string mode = "Lead"; ///< Visible mode or capability message.

    /** @brief Translate a drag in pixels to ground motion.
     * @param dx Horizontal drag.
     * @param dy Vertical drag.
     */
    void drag(double dx, double dy) {
        if (ground.drag_pixels(dx, dy)) {
            flight.reset();
            mode = "manual";
        }
    }
    /** @brief Apply relative zoom within advertised bounds.
     * @param delta Dimensionless change in map level.
     */
    void zoom(double delta) {
        if (!flight)
            ground.zoom(delta);
    }
    /** @brief Resume tracking the lead entity.
     */
    void follow() {
        flight.reset();
        if (explore)
            return;
        ground.track_entity("lead");
        mode = "Lead";
    }
    /** @brief Suspend tracking and reset bearing to true north.
     */
    void north() {
        flight.reset();
        if (ground.north())
            mode = "manual";
    }
    /** @brief Dispatch a press to the embedded controls.
     * @param x Horizontal pixel coordinate.
     * @param y Vertical pixel coordinate.
     * @param size Drawable dimensions.
     * @return Whether a button handled the press.
     */
    bool button(double x, double y, Viewport size) {
        if (panel && renderer && panel->press(x, y, size, *renderer, camera.view().zoom_level))
            return true;
        if (!embedded)
            return false;
        const auto rects = control_rects(size, explore);
        for (int i = 0; i < 9; ++i) {
            const auto r = rects[i];
            if (r.w < 20 || r.h < 20 || x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h)
                continue;
            if (i == 0)
                zoom(0.5);
            if (i == 1)
                zoom(-0.5);
            if (i == 2)
                follow();
            if (i == 3)
                north();
            if (i == 4 || i == 5) {
                flight.reset();
                ground.suspend();
                mode = "manual";
                ground.tilt(i == 4 ? 0.0 : std::min(0.75, camera.limits().maximum_tilt_rad));
            }
            if (i == 7)
                choose_layer();
            if (i == 8)
                exit_requested = true;
            if (i == 6 && initial_view) {
                flight.reset();
                if (ground.reset_view(*initial_view))
                    mode = "manual";
            }
            return true;
        }
        return false;
    }
    /** @brief Track contacts for navigation and button gestures.
     * @param event SDL touch event.
     * @param size Drawable dimensions in pixels.
     */
    void touch(const SDL_TouchFingerEvent& event, Viewport size) {
        const auto key = std::pair{event.touchId, event.fingerId};
        if (event.type == SDL_FINGERUP) {
            fingers.erase(key);
            button_fingers.erase(key);
            return;
        }
        const auto position =
            std::pair{double(event.x) * size.width_px, double(event.y) * size.height_px};
        if (event.type == SDL_FINGERDOWN && button(position.first, position.second, size)) {
            button_fingers.insert(key);
            return;
        }
        if (button_fingers.contains(key))
            return;
        if (event.type == SDL_FINGERDOWN || !fingers.contains(key)) {
            fingers[key] = position;
            return;
        }
        const auto old = fingers.at(key);
        fingers[key] = position;
        std::optional<GesturePoint> other_point;
        if (fingers.size() == 2) {
            const auto& other = fingers.begin()->first == key ? std::next(fingers.begin())->second
                                                              : fingers.begin()->second;
            other_point = GesturePoint{other.first, other.second};
        }
        const auto motion =
            interpret_gesture(static_cast<unsigned>(fingers.size()), {old.first, old.second},
                              {position.first, position.second}, size.height_px, other_point);
        if (motion.drag_x != 0 || motion.drag_y != 0)
            drag(motion.drag_x, motion.drag_y);
        if (motion.zoom != 0)
            zoom(motion.zoom);
        if (motion.orbit_rad != 0)
            ground.orbit(motion.orbit_rad);
        if (motion.tilt_rad != 0) {
            flight.reset();
            ground.suspend();
            ground.tilt(camera.view().pitch_rad + motion.tilt_rad);
            mode = "manual";
        }
    }
    /** @brief Process desktop and touch gestures.
     * @param event SDL input from the owning window.
     * @param size Drawable size for normalized touch input.
     * @return False when the user requests exit.
     */
    bool handle(const SDL_Event& event, Viewport size) {
        if (event.type == SDL_QUIT ||
            (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE))
            return false;
        if (input_debug && (event.type == SDL_FINGERDOWN || event.type == SDL_FINGERUP ||
                            event.type == SDL_FINGERMOTION || event.type == SDL_MULTIGESTURE ||
                            event.type == SDL_MOUSEMOTION || event.type == SDL_MOUSEWHEEL ||
                            event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP))
            std::cerr << "EarthForge input type=" << event.type
                      << " active_fingers=" << fingers.size() << '\n';
        if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            fingers.clear();
            button_fingers.clear();
            button_drag = false;
        }
        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT &&
            event.button.which != SDL_TOUCH_MOUSEID)
            button_drag =
                button(drawable_coordinate(event.button.x, window_width, size.width_px),
                       drawable_coordinate(event.button.y, window_height, size.height_px), size);
        if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT)
            button_drag = false;
        if (event.type == SDL_MOUSEMOTION && event.motion.which != SDL_TOUCH_MOUSEID &&
            !button_drag && (event.motion.state & SDL_BUTTON_LMASK))
            drag(drawable_coordinate(event.motion.xrel, window_width, size.width_px),
                 drawable_coordinate(event.motion.yrel, window_height, size.height_px));
        if (event.type == SDL_MOUSEWHEEL) {
            const double direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1;
            zoom(direction * event.wheel.preciseY * 0.25);
        }
        if (event.type == SDL_MULTIGESTURE && fingers.size() < 2 && event.mgesture.numFingers == 2)
            zoom(event.mgesture.dDist * 8);
        if (event.type == SDL_FINGERDOWN || event.type == SDL_FINGERUP ||
            event.type == SDL_FINGERMOTION)
            touch(event.tfinger, size);
        if (exit_requested)
            return false;
        if (event.type != SDL_KEYDOWN)
            return true;
        const auto key = event.key.keysym.sym;
        if (key == SDLK_ESCAPE) {
            if (panel && panel->open) {
                panel->open = false;
                return true;
            }
            return false;
        }
        if (key == SDLK_l) {
            if (!event.key.repeat)
                choose_layer();
            return true;
        }
        if (explore &&
            (key == SDLK_v || key == SDLK_a || key == SDLK_c || key == SDLK_o || key == SDLK_k))
            return true;
        if (key == SDLK_v || key == SDLK_a) {
            flight.reset();
            if (key == SDLK_v)
                ground.track_entity("lead");
            else
                ground.track_entity("ABC123");
            mode = key == SDLK_v ? "Lead" : "Relay";
        } else if (key == SDLK_c || key == SDLK_o || key == SDLK_k) {
            if (!camera.limits().flight) {
                mode = "flight unsupported";
                return true;
            }
            ground.suspend();
            flight = key == SDLK_c   ? FlightMode::chase
                     : key == SDLK_o ? FlightMode::orbit
                                     : FlightMode::cockpit;
            mode = key == SDLK_c ? "chase" : key == SDLK_o ? "orbit" : "cockpit";
        } else if (!flight) {
            if (key == SDLK_LEFT || key == SDLK_RIGHT)
                ground.orbit(key == SDLK_LEFT ? -0.1 : 0.1);
            if (key == SDLK_UP || key == SDLK_DOWN)
                ground.tilt(camera.view().pitch_rad + (key == SDLK_UP ? 0.1 : -0.1));
            if (key == SDLK_EQUALS || key == SDLK_PLUS || key == SDLK_KP_PLUS)
                zoom(0.25);
            if (key == SDLK_MINUS || key == SDLK_KP_MINUS)
                zoom(-0.25);
            if (key == SDLK_n)
                north();
        }
        return true;
    }
};

double milliseconds(Clock::duration elapsed) {
    return std::chrono::duration<double, std::milli>(elapsed).count();
}
void report_samples(const char* name, std::vector<double> samples) {
    if (samples.empty())
        return;
    std::sort(samples.begin(), samples.end());
    const auto percentile = [&](double p) {
        return samples.at(static_cast<std::size_t>(std::ceil(p * samples.size())) - 1);
    };
    const auto tail = std::max<std::size_t>(1, (samples.size() + 99) / 100);
    const double slow = std::accumulate(samples.end() - tail, samples.end(), 0.0) / tail;
    std::cerr << name << " mean_ms="
              << std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size()
              << " p50_ms=" << percentile(0.5) << " p95_ms=" << percentile(0.95)
              << " p99_ms=" << percentile(0.99) << " max_ms=" << samples.back()
              << " slowest_1pct_equivalent_fps=" << (slow > 0 ? 1000 / slow : 0) << '\n';
}
/** @brief Generate viewer marker artwork.
 * @param green Green channel intensity.
 * @return North-facing premultiplied sprite.
 */
EntityIcon pointer_icon(std::uint8_t green) {
    EntityIcon icon{24, 24, std::vector<std::uint8_t>(24 * 24 * 4)};
    for (int y = 1; y < 23; ++y)
        for (int x = 0; x < 24; ++x) {
            const double dx = std::abs(x - 11.5);
            if (dx > y * 0.47 || y > 17 + dx * 0.5)
                continue;
            auto* pixel = icon.rgba.data() + 4 * (24 * y + x);
            pixel[0] = dx > y * 0.4 ? 255 : 32;
            pixel[1] = green;
            pixel[2] = 255;
            pixel[3] = 255;
        }
    return icon;
}
/** @brief Cycle synthetic traffic density and selection at a simulated 60 Hz.
 */
struct Stress {
    unsigned previous = 0;     ///< Previous synthetic population.
    std::string selected;      ///< Highlighted synthetic track ID.
    std::vector<Entity> batch; ///< Reusable report storage.
    /** @brief Update synthetic tracks for a display tick.
     * @param entities Mutable scene inventory.
     * @param center WGS84 traffic center in radians.
     * @param tick Elapsed simulation ticks.
     * @param maximum Peak track count.
     */
    void advance(Entities& entities, GeographicPoint center, std::size_t tick, unsigned maximum) {
        const unsigned phase = (tick / 60) % 3;
        const unsigned count = phase == 0 ? 0 : phase == 1 ? (maximum + 1) / 2 : maximum;
        for (unsigned i = count; i < previous; ++i)
            entities.remove(std::to_string(i));
        previous = count;
        batch.resize(count);
        for (unsigned i = 0; i < count; ++i) {
            auto& e = batch[i];
            e.id = std::to_string(i);
            e.update_hz = 60;
            e.timestamp_s = tick / 60.0;
            const double angle = i * 2.399963 + tick * 0.002;
            const double radius = 0.0002 + 0.000015 * (i % 30);
            e.position = {std::remainder(center.longitude_rad + radius * std::cos(angle),
                                         2 * std::numbers::pi),
                          std::clamp(center.latitude_rad + radius * std::sin(angle),
                                     -std::numbers::pi / 2, std::numbers::pi / 2)};
        }
        entities.update(batch);
        if (!selected.empty() && entities.tracks().contains(selected))
            entities.select(selected, false);
        selected = count ? batch[tick / 60 % count].id : std::string{};
        if (count)
            entities.select(selected, true);
    }
};
/** @brief Sample recorded vehicle, aircraft and trail feeds independently.
 */
struct Playback {
    const std::vector<RecordedFrame>& frames; ///< Borrowed 60 Hz recording.
    unsigned vehicle_hz, aircraft_hz,
        trail_hz; ///< Vehicle, aircraft and history sampling frequencies in hertz.
    std::size_t cycle = 0, vehicle_slot = 0, aircraft_slot = 0,
                trail_slot = 0; ///< Playback cycle and most recent feed slots.
    unsigned vehicle_updates = 0, aircraft_updates = 0, trail_updates = 0,
             interpolated = 0; ///< Feed update counts and interpolated frame count.
    bool initialized = false;  ///< Whether a first sample has been published.
    Polyline trail;            ///< Bounded aircraft history in WGS84 radians.
    /** @brief Borrow recording endpoints for one feed interval.
     */
    struct Sample {
        const RecordedFrame& a; ///< Earlier recording endpoint.
        const RecordedFrame& b; ///< Later endpoint, equal to a at the recording end.
        double fraction;        ///< Interpolation weight in the closed unit interval.
        std::size_t slot;       ///< Feed tick within the cycle.
    };
    /** @brief Locate a feed interval in the recording.
     * @param t Seconds within the playback cycle.
     * @param hz Feed frequency in hertz.
     * @return Borrowed frames and interpolation weight.
     */
    Sample sample(double t, unsigned hz) const {
        const auto slot = static_cast<std::size_t>(t * hz);
        const auto index = [&](std::size_t n) { return std::min(frames.size() - 1, n * 60 / hz); };
        const auto i = index(slot), j = index(slot + 1);
        const double f = i == j ? 0 : std::clamp((t * 60 - i) / double(j - i), 0.0, 1.0);
        return {frames[i], frames[j], f, slot};
    }
    OverlaySnapshot flight_state; ///< Compatibility snapshot for the flight camera.
    /** @brief Update sampled poses and bounded history.
     * @param entities Mutable scene inventory.
     * @param elapsed Playback time in seconds.
     * @param stress Skip recorded aircraft during synthetic traffic runs.
     */
    void advance(Entities& entities, double elapsed, bool stress) {
        const double duration = frames.size() / 60.0;
        const auto next_cycle = static_cast<std::size_t>(elapsed / duration);
        const double t = std::fmod(elapsed, duration);
        const bool reset = !initialized || next_cycle != cycle;
        cycle = next_cycle;
        const auto v = sample(t, vehicle_hz);
        const auto a = sample(t, aircraft_hz);
        const auto h = sample(t, trail_hz);
        if (reset || v.slot != vehicle_slot) {
            ++vehicle_updates;
            vehicle_slot = v.slot;
        }
        if (reset || a.slot != aircraft_slot) {
            ++aircraft_updates;
            aircraft_slot = a.slot;
        }
        auto lead =
            interpolate_entity(ground_entity(v.a.vehicle, "lead", 0, vehicle_hz),
                               ground_entity(v.b.vehicle, "lead", 1, vehicle_hz), v.fraction);
        lead.icon = "pointer";
        lead.label = "Lead";
        lead.layer = 1;
        lead.timestamp_s = elapsed;
        entities.update({&lead, 1});
        if (!stress) {
            auto target =
                interpolate_entity(airborne_entity(a.a.plane, 0, aircraft_hz),
                                   airborne_entity(a.b.plane, 1, aircraft_hz), a.fraction);
            target.icon = "relay";
            target.label = "Relay";
            target.timestamp_s = elapsed;
            entities.update({&target, 1});
            if (reset)
                trail.clear();
            if (reset || h.slot != trail_slot) {
                ++trail_updates;
                trail_slot = h.slot;
                if (trail.empty() || trail.back() != h.a.plane.position)
                    trail.push_back(h.a.plane.position);
                if (trail.size() > 256)
                    trail.erase(trail.begin());
                entities.set_history(target.id, trail, 256);
            }
            // Only the compatibility flight camera consumes the aviation snapshot.
            auto plane = a.a.plane;
            plane.position = target.position;
            plane.heading_rad = target.heading_rad;
            plane.pitch_rad = target.pitch_rad;
            plane.roll_rad = target.roll_rad;
            plane.altitude = target.altitude;
            if (plane.course_rad && a.b.plane.course_rad)
                *plane.course_rad +=
                    a.fraction *
                    std::remainder(*a.b.plane.course_rad - *plane.course_rad, 2 * std::numbers::pi);
            flight_state.aircraft = {std::move(plane)};
        }
        if (v.fraction > 0 || (!stress && a.fraction > 0))
            ++interpolated;
        initialized = true;
    }
};
void run(Options options) {
    const auto startup_begin = Clock::now();
    if (options.shared && options.pack.empty())
        throw std::invalid_argument("--shared-geography requires --map-pack");
    MapPack pack;
    if (!options.archive.empty()) {
#if defined(EARTHFORGE_VECTOR_PACK) && defined(EARTHFORGE_OSGEARTH)
        pack = earthforge::detail::road_archive(options.archive, options.dataset, options.revision,
                                               options.road_credit, options.road_bounds);
#else
        throw std::invalid_argument("Road archives require osgEarth and vector pack support");
#endif
    }
    if (!options.pack.empty()) {
        pack = open_map_pack(options.pack, options.shared);
        if (!pack.boundaries.empty())
            options.boundaries = pack.boundaries.string();
    }
#ifdef EARTHFORGE_VECTOR_PACK
    std::optional<FeatureStream> stream;
    if (options.shared)
        stream.emplace(pack);
#endif
    const auto pack_ready = Clock::now();
    Scene scene;
    scene.entities().register_icon("pointer", pointer_icon(156));
    scene.entities().register_icon("relay", pointer_icon(240));
    ThemeEditor editor;
    Stress stress;
    const auto frames = populate(scene, options);
    const auto scene_ready = Clock::now();
    auto size = options.size;
    if (options.fit_display) {
        SDL_Rect usable{};
        if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.w > 0 && usable.h > 0) {
            // Leave room for window-manager decorations and never upscale the target.
            const double scale =
                std::min({1.0, std::max(1, usable.w - 30) / static_cast<double>(size.width_px),
                          std::max(1, usable.h - 30) / static_cast<double>(size.height_px)});
            size.width_px = std::max(1u, static_cast<unsigned>(size.width_px * scale));
            size.height_px = std::max(1u, static_cast<unsigned>(size.height_px * scale));
        } else {
            std::cerr << "EarthForge: display bounds unavailable; using requested size\n";
        }
    }
    std::cerr << "EarthForge viewport: " << size.width_px << "x" << size.height_px << '\n';
    const bool globe = options.backend != "maplibre";
    const bool gl_window = globe || options.gpu_window;
    if (options.gpu_window) {
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES) ==
                    0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0) == 0);
    }
    if (globe) {
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                                        SDL_GL_CONTEXT_PROFILE_COMPATIBILITY) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24) == 0);
    }
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("EarthForge", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         size.width_px, size.height_px, gl_window ? SDL_WINDOW_OPENGL : 0),
        SDL_DestroyWindow);
    require_sdl(bool(window));
    std::unique_ptr<void, decltype(&SDL_GL_DeleteContext)> context(
        gl_window ? SDL_GL_CreateContext(window.get()) : nullptr, SDL_GL_DeleteContext);
    require_sdl(!gl_window || bool(context));
    if (!gl_window)
        require_sdl(SDL_GetWindowSurface(window.get()) != nullptr);
    unsigned probe_frame = 0;
    if (gl_window) {
        int w, h;
        SDL_GL_GetDrawableSize(window.get(), &w, &h);
        if (w <= 0 || h <= 0 || w > 16384 || h > 16384)
            throw std::runtime_error("Invalid drawable size");
        size = {unsigned(w), unsigned(h)};
    }
    LayerPanel layer_panel;
    std::optional<MapWindow> host;
    if (options.gpu_window) {
        if (SDL_GL_SetSwapInterval(0) != 0)
            std::cerr << "EarthForge: unable to disable swap interval: " << SDL_GetError() << '\n';
        int alpha = 0;
        require_sdl(SDL_GL_GetAttribute(SDL_GL_ALPHA_SIZE, &alpha) == 0);
        std::cerr << "EarthForge window alpha bits=" << alpha << '\n';
        using Toggle = void (*)(unsigned);
        using Query = void (*)(unsigned, unsigned, unsigned, int*);
        auto disable_srgb = reinterpret_cast<Toggle>(SDL_GL_GetProcAddress("glDisable"));
        auto query_encoding =
            reinterpret_cast<Query>(SDL_GL_GetProcAddress("glGetFramebufferAttachmentParameteriv"));
        const bool write_control = SDL_GL_ExtensionSupported("GL_EXT_sRGB_write_control");
        int encoding = 0;
        if (query_encoding)
            query_encoding(0x8D40, 0x0405, 0x8210, &encoding);
        std::cerr << "EarthForge window color encoding=0x" << std::hex << encoding << std::dec
                  << " srgb_write_control=" << write_control << '\n';
        if (options.linear_window && (!write_control || !disable_srgb))
            throw std::runtime_error("--linear-window requires GL_EXT_sRGB_write_control");
        host = MapWindow{[&, disable_srgb] {
                             require_sdl(SDL_GL_MakeCurrent(window.get(), context.get()) == 0);
                             if (options.linear_window)
                                 disable_srgb(0x8DB9);
                         },
                         [&] { SDL_GL_MakeCurrent(window.get(), nullptr); },
                         [&] {
                             if (options.pixel_probe &&
                                 (++probe_frame == 1 || probe_frame == 60 || probe_frame == 120)) {
                                 std::cerr << "Probe frame=" << probe_frame << '\n';
                                 probe_gpu(size);
                             }
                             paint_gpu(size, options.touch_controls, &layer_panel, options.explore);
                             SDL_GL_SwapWindow(window.get());
                         },
                         [](const char* name) { return SDL_GL_GetProcAddress(name); }};
        std::cerr << "EarthForge presentation: experimental GPU window\n";
    }
    const auto window_ready = Clock::now();
    std::string credit;
    auto renderer = renderer_for(
        options.backend, pack.style,
        [&](std::string_view text) {
            credit = text;
            if (!pack.style.empty() && !globe &&
                text.find("OpenStreetMap") == std::string_view::npos)
                credit += " · © OpenStreetMap contributors · ODbL";
        },
        [&](Viewport viewport, std::span<const unsigned char> image) {
            if (image.size() != 4ULL * viewport.width_px * viewport.height_px)
                throw std::runtime_error("Incomplete MapLibre frame");
            if (options.pixel_probe &&
                (++probe_frame == 1 || probe_frame == 60 || probe_frame == 120)) {
                std::cerr << "Probe frame=" << probe_frame << '\n';
                probe_pixels(viewport, image.data(), false, "headless");
            }
            auto* surface = SDL_GetWindowSurface(window.get());
            require_sdl(surface != nullptr);
            if (surface->w != static_cast<int>(viewport.width_px) ||
                surface->h != static_cast<int>(viewport.height_px))
                throw std::runtime_error("Unexpected window surface dimensions");
            require_sdl(SDL_LockSurface(surface) == 0);
            const int converted = SDL_ConvertPixels(
                surface->w, surface->h, SDL_PIXELFORMAT_RGBA32, image.data(), 4 * viewport.width_px,
                surface->format->format, surface->pixels, surface->pitch);
            SDL_UnlockSurface(surface);
            require_sdl(converted == 0);
            if (options.touch_controls || layer_panel.open) {
                const auto fill = [&](SDL_Rect r, const auto& red, int green = 0, int blue = 0) {
#ifdef EARTHFORGE_UI_FREETYPE
                    if constexpr (std::is_same_v<std::decay_t<decltype(red)>, Label>) {
                        if (r.y < 0 || r.y + r.h > surface->h)
                            return;
                        require_sdl(SDL_LockSurface(surface) == 0);
                        auto* dst = static_cast<unsigned char*>(surface->pixels) +
                                    r.y * surface->pitch + r.x * surface->format->BytesPerPixel;
                        const int status = SDL_ConvertPixels(
                            r.w, r.h, SDL_PIXELFORMAT_RGBA32, red.rgba.data(), red.width * 4,
                            surface->format->format, dst, surface->pitch);
                        SDL_UnlockSurface(surface);
                        require_sdl(status == 0);
                    } else
#endif
                        require_sdl(SDL_FillRect(surface, &r,
                                                 SDL_MapRGB(surface->format, red, green, blue)) ==
                                    0);
                };
                if (options.touch_controls)
                    paint_controls(viewport, fill, options.explore);
                layer_panel.paint(viewport, fill);
            }
            require_sdl(SDL_UpdateWindowSurface(window.get()) == 0);
        },
        std::move(host), options, pack);
    auto* camera = renderer->camera();
    constexpr double radians = std::numbers::pi / 180;
    const bool positioned = options.explore || options.initial_camera;
    const auto center =
        positioned ? GeographicPoint{options.longitude * radians, options.latitude * radians}
                   : frames.front().vehicle.position;
    if (!camera || !camera->set_view({center, positioned ? options.zoom : 12, 0, 0}))
        throw std::runtime_error("Initial camera outside backend limits");
#ifdef EARTHFORGE_MATHFORGE
    const auto motion = native_motion_math();
    constexpr FlightProjector flight_projector = native_flight_view;
#else
    const auto motion = navigation_math();
    constexpr FlightProjector flight_projector = navigation_flight_view;
#endif
    Controls controls{
        *camera, CameraControls(*camera, motion, camera->limits().maximum_tilt_rad), {}};
    controls.explore = options.explore;
    controls.initial_view = camera->view();
    controls.renderer = renderer.get();
    controls.panel = &layer_panel;
    if (options.explore || options.initial_camera) {
        controls.ground.suspend();
        controls.mode = "manual";
    } else
        controls.ground.track_entity("lead");
    controls.input_debug = options.input_debug;
    controls.embedded = options.touch_controls;
    if (gl_window)
        require_sdl(SDL_GL_MakeCurrent(window.get(), context.get()) == 0);
    const auto caps = renderer->capabilities();
    if ((!options.raster_url.empty() || !options.raster_next_url.empty()) &&
        (!caps.raster_overlays || options.raster_url.empty()))
        throw std::invalid_argument("Raster demo requires a supported backend and --raster-url");
    RasterOverlay demo_raster;
    demo_raster.id = "viewer-demo";
    demo_raster.tile_url = options.raster_url;
    demo_raster.enabled = !options.raster_url.empty();
    auto apply_raster = [&] {
        if (!renderer->set_raster_overlay(demo_raster))
            throw std::runtime_error("Raster demo request rejected");
        std::cerr << "Raster demo enabled=" << demo_raster.enabled
                  << " opacity=" << demo_raster.opacity
                  << " frame=" << demo_raster.frame_time << '\n';
    };
    if (demo_raster.enabled) {
        apply_raster();
        std::cerr << "Raster demo: R/F5 toggle, T/F6 opacity, Y/F7 frame\n";
    }
    const std::string capabilities =
        std::string(caps.offscreen ? "offscreen" : "window") +
        (caps.styled_boundaries ? " borders" : "") + (caps.overlay_primitives ? " overlays" : "") +
        (camera->limits().flight ? " chase/orbit/cockpit" : " map only");
    auto start = Clock::now();
    const auto benchmark_start = start;
    double render_ms = 0, ui_ms = 0, swap_ms = 0, preparation_ms = 0;
    std::size_t stage_frames = 0;
    std::cerr << "EarthForge startup pack_ms=" << milliseconds(pack_ready - startup_begin)
              << " scene_ms=" << milliseconds(scene_ready - pack_ready)
              << " window_ms=" << milliseconds(window_ready - scene_ready)
              << " renderer_camera_ms=" << milliseconds(start - window_ready) << '\n';
    unsigned stable_frames = 0;
    bool timing_ready = false;
    double startup_peak_ms = 0;
    rusage usage_start{};
    const bool usage_available = getrusage(RUSAGE_SELF, &usage_start) == 0;
    std::vector<double> processing, intervals;
    std::optional<Clock::time_point> previous_present;
    unsigned missed = 0, completed = 0;
    double first_frame_ms = 0;
    bool stopped = false;
    unsigned count = 0, fps = 0;
    std::string previous_title;
    Playback playback{frames, options.vehicle_hz, options.aircraft_hz, options.trail_hz};
    for (std::size_t tick = 0; !options.frames || tick < options.frames; ++tick) {
        const auto frame_start = Clock::now();
        if (options.seconds &&
            frame_start - benchmark_start >= std::chrono::seconds(options.seconds))
            break;
        const auto deadline = frame_start + std::chrono::nanoseconds(16666667);
        SDL_GetWindowSize(window.get(), &controls.window_width, &controls.window_height);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (!options.raster_url.empty() && event.type == SDL_KEYDOWN && !event.key.repeat) {
                const auto key = event.key.keysym.sym;
                if (key == SDLK_F5 || key == SDLK_r || key == SDLK_F6 ||
                    key == SDLK_t || key == SDLK_F7 || key == SDLK_y) {
                    if (key == SDLK_F5 || key == SDLK_r)
                        demo_raster.enabled = !demo_raster.enabled;
                    else if (key == SDLK_F6 || key == SDLK_t)
                        demo_raster.opacity = demo_raster.opacity > 0.5 ? 0.25 : 0.75;
                    else {
                        ++demo_raster.frame_time;
                        if (!options.raster_next_url.empty())
                            demo_raster.tile_url = demo_raster.tile_url == options.raster_url
                                ? options.raster_next_url : options.raster_url;
                    }
                    apply_raster();
                    continue;
                }
            }
            if (event.type == SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym >= SDLK_1 &&
                event.key.keysym.sym <= SDLK_9 &&
                renderer->toggle_native_layer(event.key.keysym.sym - SDLK_1))
                continue;
            if (options.editor && event.type == SDL_KEYDOWN && editor.handle(event.key, *renderer))
                continue;
            if (!controls.handle(event, size)) {
                stopped = true;
                break;
            }
        }
        if (stopped)
            break;
        const double playback_s =
            std::chrono::duration<double>(frame_start - benchmark_start).count();
        const auto sample_tick = static_cast<std::size_t>(playback_s * 60);
        if (!options.explore) {
            const auto index = sample_tick % frames.size();
            playback.advance(scene.entities(), playback_s, options.stress_entities != 0);
            if (options.stress_entities)
                stress.advance(scene.entities(), frames[index].vehicle.position, sample_tick,
                               options.stress_entities);
            const auto& snapshot = playback.flight_state;
            if (controls.flight && options.stress_entities) {
                controls.follow();
            }
            if (controls.flight) {
                const auto status = track_flight(*camera, snapshot, "ABC123", *controls.flight,
                                                 index / 60.0, flight_projector);
                if (status != FlightResult::applied)
                    throw std::runtime_error("Flight pose rejected: " +
                                             std::to_string(static_cast<int>(status)));
            } else if (!controls.ground.advance_entities(scene.entities()))
                throw std::runtime_error("Tracking rejected");
        }
#ifdef EARTHFORGE_VECTOR_PACK
        if (stream)
            stream->advance(*renderer, camera->view());
#endif
        if (layer_panel.open) {
            layer_panel.refresh(*renderer, camera->view().zoom_level);
            layer_panel.clamp_page(size);
        }
        const auto render_start = Clock::now();
        if (!scene.render(*renderer, size))
            throw std::runtime_error("Backend rejected scene");
        const auto render_end = Clock::now();
        auto ui_end = render_end;
        if (globe) {
            const auto view = camera->view();
            const auto flight = camera->flight_view();
            const auto point = flight ? flight->eye : view.center;
            constexpr double degrees = 180.0 / std::numbers::pi;
            char position[128];
            std::snprintf(position, sizeof(position), "Lat %.5f  Lon %.5f",
                          point.latitude_rad * degrees, point.longitude_rad * degrees);
            char zoom[48];
            std::snprintf(zoom, sizeof(zoom), "Zoom %.2f  Alt ", view.zoom_level);
            const auto surface = renderer->surface_readout();
            const auto altitude = surface ? std::to_string(std::lround(surface->altitude_m)) + " m"
                                          : std::string("--");
            std::string imagery = "unavailable";
            for (const auto& layer : renderer->native_layers()) {
                constexpr std::string_view prefix = "Satellite / ";
                if (layer.name.starts_with(prefix))
                    imagery = layer.name.substr(prefix.size());
            }
            paint_gpu(size, options.touch_controls, &layer_panel, options.explore,
                      {position, zoom + altitude, "Imagery " + imagery});
            ui_end = Clock::now();
            SDL_GL_SwapWindow(window.get());
        }
        if (options.benchmark) {
            preparation_ms += milliseconds(render_start - frame_start);
            render_ms += milliseconds(render_end - render_start);
            ui_ms += milliseconds(ui_end - render_end);
            swap_ms += milliseconds(Clock::now() - ui_end);
            ++stage_frames;
        }
        ++completed;
        if (!timing_ready) {
            const auto presented = Clock::now();
            const double cost = milliseconds(presented - frame_start);
            startup_peak_ms = std::max(startup_peak_ms, cost);
            if (completed == 1)
                std::cerr << "EarthForge startup first_present_ms="
                          << milliseconds(presented - startup_begin) << '\n';
            stable_frames = presented <= deadline ? stable_frames + 1 : 0;
            if (stable_frames >= 30) {
                timing_ready = true;
                std::cerr << "EarthForge startup timing_stable_ms="
                          << milliseconds(presented - startup_begin) << " frames=" << completed
                          << " peak_processing_ms=" << startup_peak_ms << '\n';
            }
        }
        if (options.benchmark) {
            const auto presented = Clock::now();
            if (!previous_present)
                first_frame_ms = milliseconds(presented - benchmark_start);
            else {
                processing.push_back(milliseconds(presented - frame_start));
                intervals.push_back(milliseconds(presented - *previous_present));
                if (presented > deadline)
                    ++missed;
            }
            previous_present = presented;
        }
        ++count;
        const auto now = Clock::now();
        const double seconds = std::chrono::duration<double>(now - start).count();
        if (seconds >= 0.5) {
            fps = static_cast<unsigned>(std::lround(count / seconds));
            count = 0;
            start = now;
        }
        std::string heights;
        if (auto sample = renderer->surface_readout()) {
            auto metres = [](std::optional<double> value) -> std::string {
                return value ? std::to_string(std::lround(*value)) + " m" : "n/a";
            };
            auto scale = std::to_string(sample->exaggeration);
            scale.erase(scale.find_last_not_of('0') + 1);
            if (scale.back() == '.')
                scale.pop_back();
            heights = " | HAE " + metres(sample->altitude_m) + " | Ground " +
                      metres(sample->source_m) + " | Mesh " + metres(sample->mesh_m) + " (" +
                      scale + "x) | Clearance " +
                      (sample->mesh_m ? metres(sample->altitude_m - *sample->mesh_m) : "n/a");
        }
        const auto title = "EarthForge | " + options.backend + " | " + std::to_string(fps) +
                           " FPS | " + (timing_ready ? "" : "warming | ") + controls.mode +
                           heights + " | " + credit + " | " + capabilities +
                           (options.editor ? " | " + editor.status : "");
        if (previous_title != title) {
            SDL_SetWindowTitle(window.get(), title.c_str());
            previous_title = title;
        }
        std::this_thread::sleep_until(deadline);
    }
    std::cerr << "EarthForge playback vehicle_samples=" << playback.vehicle_updates
              << " aircraft_sample_slots=" << playback.aircraft_updates
              << " trail_samples=" << playback.trail_updates
              << " interpolated_frames=" << playback.interpolated
              << " stress=" << (options.stress_entities != 0) << '\n';
    if (!timing_ready)
        std::cerr << "EarthForge startup timing not stable before exit; frames=" << completed
                  << " peak_processing_ms=" << startup_peak_ms << '\n';
    if (options.benchmark) {
        const double elapsed =
            std::chrono::duration<double>(Clock::now() - benchmark_start).count();
        std::cerr << "===== EarthForge benchmark =====\n"
                  << "frames=" << completed << " elapsed_s=" << elapsed
                  << " loop_fps=" << completed / elapsed << " first_frame_ms=" << first_frame_ms
                  << " warm_missed_deadlines=" << missed << " interrupted=" << stopped
                  << " stress_aircraft_max=" << options.stress_entities
                  << " stress_entities_max=" << options.stress_entities << '\n';
#ifdef EARTHFORGE_VECTOR_PACK
        if (stream)
            stream->report();
#endif
        if (stage_frames)
            std::cerr << "stage_mean_ms preparation=" << preparation_ms / stage_frames
                      << " render=" << render_ms / stage_frames << " ui=" << ui_ms / stage_frames
                      << " swap=" << swap_ms / stage_frames << '\n';
        if (const auto native = renderer->globe_statistics(); native && native->frames) {
            const double scale = 1000.0 / native->frames;
            std::cerr << "globe_stage_mean_ms camera=" << native->camera_s * scale
                      << " geography=" << native->geography_s * scale
                      << " boundaries=" << native->boundary_s * scale
                      << " overlays=" << native->overlay_s * scale
                      << " traversal=" << native->traversal_s * scale << '\n'
                      << "globe_cache frames=" << native->frames
                      << " boundary_hits=" << native->boundary_hits
                      << " boundary_rebuilds=" << native->boundary_rebuilds
                      << " dash_updates=" << native->dash_updates << '\n';
        }
        report_samples("warm_processing", processing);
        report_samples("presentation_interval", intervals);
        const double interval_sum = std::accumulate(intervals.begin(), intervals.end(), 0.0);
        if (interval_sum > 0)
            std::cerr << "warm_presentation_fps=" << 1000 * intervals.size() / interval_sum << '\n';
        rusage usage{};
        if (usage_available && getrusage(RUSAGE_SELF, &usage) == 0) {
            const auto seconds = [](timeval t) { return t.tv_sec + t.tv_usec / 1000000.0; };
            const double cpu = seconds(usage.ru_utime) + seconds(usage.ru_stime) -
                               seconds(usage_start.ru_utime) - seconds(usage_start.ru_stime);
            std::cerr << "process_cpu_s=" << cpu << " cpu_percent_one_core=" << 100 * cpu / elapsed
                      << " process_peak_rss_kib=" << usage.ru_maxrss << '\n';
        }
    }
}
} // namespace

int main(int argc, char** argv) try {
    const auto options = parse(argc, argv);
    if (options.print_archive) {
        if (options.archive.empty())
            throw std::invalid_argument("--print-road-archive cannot use --map-pack");
        std::cout << options.archive << '\n';
        return 0;
    }
    if (options.backend.empty())
        throw std::invalid_argument("Specify --backend maplibre|osgearth|cesium");
    if (options.software)
        require_sdl(SDL_setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1) == 0);
#ifndef EARTHFORGE_MATHFORGE
    std::string error;
    auto navigation = earthforge::NavigationRuntime::start(error);
    if (!navigation)
        throw std::runtime_error(error);
#endif
    if (options.backend == "maplibre" && !options.gpu_window)
        SDL_SetHintWithPriority(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0", SDL_HINT_OVERRIDE);
    require_sdl(SDL_Init(SDL_INIT_VIDEO) == 0);
    /** @brief Own the SDL subsystem for the duration of the event loop. */
    struct Video {
        /** @brief Shut down SDL after the last context is released. */
        ~Video() { SDL_Quit(); }
    } video;
    run(options);
    return 0;
} catch (const std::exception& error) {
    std::cerr << "earthforge-viewer: " << error.what() << '\n';
    return 1;
}
