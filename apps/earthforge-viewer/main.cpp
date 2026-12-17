// SPDX-License-Identifier: MIT
#include "scenario.hpp"
#include "earthforge/datasets/map_pack.hpp"
#include "earthforge/backends/native.hpp"
#include "earthforge/camera/camera_controls.hpp"
#include "earthforge/camera/navigation_runtime.hpp"
#include "earthforge/datasets/geojson_boundary_provider.hpp"
#include "earthforge/scene/scene.hpp"
#include <SDL.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <thread>

namespace {
using namespace earthforge;
using Clock = std::chrono::steady_clock;

/** @brief Launch settings shared across the three native engines. */
struct Options {
    std::string backend, scenario; ///< Engine and optional offline paths.
    std::string boundaries = EARTHFORGE_BOUNDARIES; ///< Directory of attributed GeoJSON files.
    std::string pack; ///< Optional complete ORC map-builder output directory.
    Viewport size{1280, 720}; ///< Fixed drawable dimensions in pixels.
    unsigned frames = 0; ///< Zero keeps the window open until quit.
    bool fit_display = false; ///< Fit the requested aspect ratio to the usable display.
    bool software = false; ///< Request Mesa software rendering.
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
    for (int i = 1; i < argc; ++i) {
        const std::string_view key(argv[i]);
        if (key == "--fit-display" || key == "--fixed-size") {
            options.fit_display = key == "--fit-display";
            continue;
        }
        if (key == "--software") {
            options.software = true;
            continue;
        }
        if (++i == argc) throw std::invalid_argument("Missing option value");
        if (key == "--backend") options.backend = argv[i];
        else if (key == "--scenario") options.scenario = argv[i];
        else if (key == "--map-pack") options.pack = argv[i];
        else if (key == "--boundaries") options.boundaries = argv[i];
        else if (key == "--width") options.size.width_px = positive(argv[i]);
        else if (key == "--height") options.size.height_px = positive(argv[i]);
        else if (key == "--frames") options.frames = positive(argv[i]);
        else throw std::invalid_argument("Unknown option " + std::string(key));
    }
    if (options.size.width_px > 16384 || options.size.height_px > 16384)
        throw std::invalid_argument("Maximum dimension is 16384 pixels");
    return options;
}

std::vector<RecordedFrame> populate(Scene& scene, const Options& options) {
    {
        constexpr auto kind = DatasetKind::boundaries;
        Catalog files(options.boundaries, {
            {"states", "U.S. Census Bureau 2024", kind, "us_state_boundaries.geojson"},
            {"countries", "Natural Earth 5.1.2", kind, "world_country_boundaries.geojson"},
            {"provinces", "Natural Earth 5.1.2", kind, "ca_province_territory_boundaries.geojson"}});
        GeoJsonBoundaryProvider provider(read_boundary_documents(files, "states", "countries", "provinces"));
        scene.load_boundaries(provider);
    }
    std::vector<RecordedFrame> frames;
    if (options.scenario.empty()) {
        for (int i = 0; i < 1800; ++i) {
            RecordedFrame sample{};
            const double t = i / 60.0;
            sample.vehicle = {{-1.8171 + t*0.000007, 0.8549}, std::numbers::pi/2};
            auto& plane = sample.plane;
            plane.icao = "ABC123";
            plane.position = {-1.8174 + t*0.00003, 0.855};
            plane.heading_rad = plane.course_rad = std::numbers::pi/2;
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
    if (!success) throw std::runtime_error(SDL_GetError());
}

std::unique_ptr<RendererIf> renderer_for(const std::string& name, const std::string& style, CreditSink credit, ImageSink image) {
#ifdef EARTHFORGE_MAPLIBRE
    if (name == "maplibre") return make_maplibre(credit, image, style);
#endif
#ifdef EARTHFORGE_OSGEARTH
    if (name == "osgearth") return make_osgearth(credit, true);
#endif
#ifdef EARTHFORGE_CESIUM
    if (name == "cesium") return make_cesium_native(credit, true);
#endif
    (void)style;
    (void)credit;
    (void)image;
    throw std::invalid_argument("Unknown or disabled backend: " + name);
}

/** @brief Event state shared by map and globe surfaces. */
struct Controls {
    CameraIf& camera; ///< Borrowed until the renderer is destroyed.
    CameraControls ground; ///< Shared navigation controller.
    std::optional<FlightMode> flight; ///< Active free-eye tracking mode.
    std::string mode = "vehicle"; ///< Visible mode or capability message.

    /** @brief Translate a drag in pixels to ground motion.
     * @param dx Horizontal drag.
     * @param dy Vertical drag.
     */
    void drag(double dx, double dy) {
        const auto view = camera.view();
        const double scale = ground_metres_per_pixel(view);
        if (ground.pan(-dx*scale, dy*scale)) {
            flight.reset();
            mode = "manual";
        }
    }
    /** @brief Apply relative zoom within advertised bounds.
     * @param delta Dimensionless change in map level.
     */
    void zoom(double delta) {
        auto view = camera.view();
        const auto limits = camera.limits();
        view.zoom_level = std::clamp(view.zoom_level + delta, limits.minimum_zoom_level,
                                     limits.maximum_zoom_level);
        if (!flight) camera.set_view(view);
    }
    /** @brief Process desktop and touch gestures.
     * @param event SDL input from the owning window.
     * @param size Drawable size for normalized touch input.
     * @return False when the user requests exit.
     */
    bool handle(const SDL_Event& event, Viewport size) {
        if (event.type == SDL_QUIT) return false;
        if (event.type == SDL_MOUSEMOTION && event.motion.which != SDL_TOUCH_MOUSEID &&
            (event.motion.state & SDL_BUTTON_LMASK)) drag(event.motion.xrel, event.motion.yrel);
        if (event.type == SDL_MOUSEWHEEL) zoom(event.wheel.y*0.25);
        if (event.type == SDL_FINGERMOTION && SDL_GetNumTouchFingers(event.tfinger.touchId) == 1)
            drag(event.tfinger.dx*size.width_px, event.tfinger.dy*size.height_px);
        if (event.type == SDL_MULTIGESTURE) zoom(event.mgesture.dDist*8);
        if (event.type != SDL_KEYDOWN) return true;
        const auto key = event.key.keysym.sym;
        if (key == SDLK_ESCAPE) return false;
        if (key == SDLK_v || key == SDLK_a) {
            flight.reset();
            if (key == SDLK_v) ground.follow_vehicle();
            else ground.track_aircraft("ABC123");
            mode = key == SDLK_v ? "vehicle" : "aircraft";
        } else if (key == SDLK_c || key == SDLK_o || key == SDLK_k) {
            if (!camera.limits().flight) {
                mode = "flight unsupported";
                return true;
            }
            ground.suspend();
            flight = key == SDLK_c ? FlightMode::chase :
                     key == SDLK_o ? FlightMode::orbit : FlightMode::cockpit;
            mode = key == SDLK_c ? "chase" : key == SDLK_o ? "orbit" : "cockpit";
        } else if (!flight) {
            if (key == SDLK_LEFT || key == SDLK_RIGHT) ground.orbit(key == SDLK_LEFT ? -0.1 : 0.1);
            if (key == SDLK_UP || key == SDLK_DOWN)
                ground.tilt(camera.view().pitch_rad + (key == SDLK_UP ? 0.1 : -0.1));
            if (key == SDLK_EQUALS || key == SDLK_MINUS) zoom(key == SDLK_EQUALS ? 0.25 : -0.25);
        }
        return true;
    }
};

void run(Options options) {
    MapPack pack;
    if (!options.pack.empty()) {
        pack = open_map_pack(options.pack);
        options.boundaries = pack.boundaries.string();
    }
    Scene scene;
    const auto frames = populate(scene, options);
    auto size = options.size;
    if (options.fit_display) {
        SDL_Rect usable{};
        if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.w > 0 && usable.h > 0) {
            // Leave room for window-manager decorations and never upscale the target.
            const double scale = std::min({1.0,
                std::max(1, usable.w - 30) / static_cast<double>(size.width_px),
                std::max(1, usable.h - 30) / static_cast<double>(size.height_px)});
            size.width_px = std::max(1u, static_cast<unsigned>(size.width_px * scale));
            size.height_px = std::max(1u, static_cast<unsigned>(size.height_px * scale));
        } else {
            std::cerr << "EarthForge: display bounds unavailable; using requested size\n";
        }
    }
    std::cerr << "EarthForge viewport: " << size.width_px << "x" << size.height_px << '\n';
    const bool globe = options.backend != "maplibre";
    if (globe) {
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY) == 0);
        require_sdl(SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24) == 0);
    }
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("EarthForge", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         size.width_px, size.height_px, globe ? SDL_WINDOW_OPENGL : 0), SDL_DestroyWindow);
    require_sdl(bool(window));
    std::unique_ptr<void, decltype(&SDL_GL_DeleteContext)> context(
        globe ? SDL_GL_CreateContext(window.get()) : nullptr, SDL_GL_DeleteContext);
    require_sdl(!globe || bool(context));
    if (!globe) require_sdl(SDL_GetWindowSurface(window.get()) != nullptr);
    std::string credit;
    auto renderer = renderer_for(options.backend, pack.style, [&](std::string_view text) { credit = text;
            if (!pack.style.empty() && !globe) credit += " · © OpenStreetMap contributors · ODbL"; },
        [&](Viewport viewport, std::span<const unsigned char> image) {
            if (image.size() != 4ULL*viewport.width_px*viewport.height_px)
                throw std::runtime_error("Incomplete MapLibre frame");
            auto* surface = SDL_GetWindowSurface(window.get());
            require_sdl(surface != nullptr);
            if (surface->w != static_cast<int>(viewport.width_px) ||
                surface->h != static_cast<int>(viewport.height_px))
                throw std::runtime_error("Unexpected window surface dimensions");
            require_sdl(SDL_LockSurface(surface) == 0);
            const int converted = SDL_ConvertPixels(surface->w, surface->h,
                SDL_PIXELFORMAT_RGBA32, image.data(), 4*viewport.width_px,
                surface->format->format, surface->pixels, surface->pitch);
            SDL_UnlockSurface(surface);
            require_sdl(converted == 0);
            require_sdl(SDL_UpdateWindowSurface(window.get()) == 0);
        });
    auto* camera = renderer->camera();
    if (!camera || !camera->set_view({frames.front().vehicle.position, 12, 0, 0}))
        throw std::runtime_error("Initial camera outside backend limits");
    Controls controls{*camera, CameraControls(*camera, navigation_math(), camera->limits().maximum_tilt_rad), {}};
    controls.ground.follow_vehicle();
    const auto caps = renderer->capabilities();
    const std::string capabilities = std::string(caps.offscreen ? "offscreen" : "window") +
        (caps.styled_boundaries ? " borders" : "") + (caps.overlay_primitives ? " overlays" : "") +
        (camera->limits().flight ? " chase/orbit/cockpit" : " map only");
    auto start = Clock::now();
    unsigned count = 0, fps = 0;
    std::string previous_title;
    for (std::size_t tick = 0; !options.frames || tick < options.frames; ++tick) {
        const auto deadline = Clock::now() + std::chrono::nanoseconds(16666667);
        SDL_Event event;
        while (SDL_PollEvent(&event)) if (!controls.handle(event, size)) return;
        const auto index = tick % frames.size();
        if (!index) scene.overlays().update_aircraft({});
        scene.overlays().update_vehicle(frames[index].vehicle);
        scene.overlays().update_track(frames[index].plane);
        const auto& snapshot = scene.overlays().snapshot();
        if (controls.flight) {
            const auto status = track_flight(*camera, snapshot, "ABC123", *controls.flight,
                                              index/60.0, navigation_flight_view);
            if (status != FlightResult::applied)
                throw std::runtime_error("Flight pose rejected: " + std::to_string(static_cast<int>(status)));
        } else if (!controls.ground.advance(snapshot)) throw std::runtime_error("Tracking rejected");
        if (!scene.render(*renderer, size)) throw std::runtime_error("Backend rejected scene");
        if (globe) SDL_GL_SwapWindow(window.get());
        ++count;
        const auto now = Clock::now();
        const double seconds = std::chrono::duration<double>(now-start).count();
        if (seconds >= 0.5) {
            fps = static_cast<unsigned>(std::lround(count/seconds));
            count = 0;
            start = now;
        }
        const auto title = "EarthForge | " + options.backend + " | " + std::to_string(fps) +
            " FPS | " + controls.mode + " | " + credit + " | " + capabilities;
        if (previous_title != title) {
            SDL_SetWindowTitle(window.get(), title.c_str());
            previous_title = title;
        }
        std::this_thread::sleep_until(deadline);
    }
}
}

int main(int argc, char** argv) try {
    const auto options = parse(argc, argv);
    if (options.backend.empty()) throw std::invalid_argument("Specify --backend maplibre|osgearth|cesium");
    if (options.software) require_sdl(SDL_setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1) == 0);
    std::string error;
    auto navigation = earthforge::NavigationRuntime::start(error);
    if (!navigation) throw std::runtime_error(error);
    if (options.backend == "maplibre")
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
