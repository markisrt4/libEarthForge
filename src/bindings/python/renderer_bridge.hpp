#pragma once
#include "earthforge/backends/asset_renderer.hpp"
#ifdef EARTHFORGE_PY_STREAM
#include "earthforge/geography/feature_stream.hpp"
#endif
#include <cstdio>
#include <mutex>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <thread>
#include <vector>

namespace earthforge::python {
namespace py = pybind11;
enum class Backend { maplibre, osgearth };

/// Captured image with independently retained pixel storage.
struct Frame {
    Viewport viewport{};               ///< Dimensions of the captured image.
    std::vector<unsigned char> pixels; ///< Captured pixel bytes.
};

/// Shared callback output retained independently of the renderer.
struct Output {
    std::mutex mutex;             ///< Protects frame and attribution updates.
    std::shared_ptr<Frame> frame; ///< Latest captured image, if available.
    std::string credit;           ///< Latest source attribution.
};

/// Python-facing native renderer restricted to its construction thread.
class Renderer {
  public:
    /** @brief Construct a native renderer and initialize its camera.
     * @param backend Requested native backend.
     * @param root Asset directory, empty for an asset-free renderer.
     * @param view Initial camera state.
     * @throws std::runtime_error Backend unavailable or initial camera rejected.
     */
    Renderer(Backend backend, const std::string& root, const MapCamera& view)
        : owner_(std::this_thread::get_id()), output_(std::make_shared<Output>()) {
        auto credit = [out = output_](std::string_view value) {
            std::lock_guard lock(out->mutex);
            out->credit = value;
        };
        AssetRendererOptions options;
        options.root = root;
        options.initial_view = view;
        switch (backend) {
        case Backend::maplibre:
#if defined(EARTHFORGE_PY_MAPLIBRE)
        {
            auto image = [out = output_](Viewport viewport, std::span<const unsigned char> pixels) {
                auto frame = std::make_shared<Frame>();
                frame->viewport = viewport;
                frame->pixels.assign(pixels.begin(), pixels.end());
                std::lock_guard lock(out->mutex);
                out->frame = std::move(frame);
            };
            if (root.empty())
                renderer_ = make_maplibre(credit, image);
#if defined(EARTHFORGE_PY_ASSETS)
            else
                renderer_ = make_maplibre_assets(options, credit, image);
#endif
            break;
        }
#else
            break;
#endif
        case Backend::osgearth:
#if defined(EARTHFORGE_PY_OSGEARTH)
            if (root.empty())
                renderer_ = make_osgearth(credit);
            else
                renderer_ = make_globe_assets(options, credit);
#endif
            break;
        }
        if (!renderer_)
            throw std::runtime_error("Requested backend or asset support unavailable");
        if (!renderer_->camera() || !renderer_->camera()->set_view(view))
            throw std::runtime_error("Initial camera rejected");
    }
    ~Renderer() {
        // Never destroy a graphics backend on a foreign thread.
        // Explicit close on the owner is required before transferring ownership.
        if (renderer_ && owner_ != std::this_thread::get_id()) {
            std::fputs(
                "EarthForge: renderer abandoned on foreign thread; native resources retained\n",
                stderr);
            (void)renderer_.release();
        }
    }
    /// Release streaming and rendering resources on the owning thread.
    void close() {
        check_thread();
#ifdef EARTHFORGE_PY_STREAM
        stream_.reset();
#endif
        renderer_.reset();
    }
    /** @brief Request a camera state.
     * @param view Requested camera state.
     * @return Whether the camera accepted the request.
     */
    bool set_view(const MapCamera& view) { return active().camera()->set_view(view); }
    /** @brief Inspect the camera. @return Current camera state. */
    MapCamera view() { return active().camera()->view(); }
    /** @brief Enable shared geographic streaming when supported.
     * @param root Geographic asset directory.
     */
    void enable_geography(const std::string& root) {
        auto& renderer = active();
#ifdef EARTHFORGE_PY_STREAM
        if (!renderer.capabilities().geography)
            throw std::runtime_error("Backend does not support shared geography");
        auto stream = std::make_unique<FeatureStream>(open_map_pack(root, true));
        stream_ = std::move(stream);
#else
        (void)renderer;
        (void)root;
        throw std::runtime_error("Native vector streaming was not built");
#endif
    }
    /** @brief Inspect stream readiness. @return True when the stream is ready. */
    bool geography_ready() {
        active();
#ifdef EARTHFORGE_PY_STREAM
        return stream_ && stream_->ready();
#else
        return false;
#endif
    }
    /** @brief Advance geography and render a frame.
     * @param viewport Requested render dimensions.
     * @return Backend rendering result.
     */
    bool render(Viewport viewport) {
        auto& renderer = active();
        advance_geography(renderer);
        return renderer.render(viewport);
    }
    /** @brief Advance geography and render entities.
     * @param viewport Requested render dimensions.
     * @param entities Entities to present.
     * @return Backend rendering result.
     */
    bool render_entities(Viewport viewport, const Entities& entities) {
        auto& renderer = active();
        advance_geography(renderer);
        return renderer.render_entities(viewport, entities);
    }
    /** @brief Inspect submission statistics. @return Submitted frame count. */
    std::uint64_t submitted() { return active().statistics().submitted; }
    /** @brief Retain the latest captured frame.
     * @return Shared frame ownership, or null before capture.
     */
    std::shared_ptr<Frame> frame() {
        active();
        std::lock_guard lock(output_->mutex);
        return output_->frame;
    }
    /** @brief Copy the latest captured image into Python bytes.
     * @return Pixel bytes, empty before capture.
     */
    py::bytes image() {
        auto value = frame();
        if (!value)
            return py::bytes();
        return py::bytes(reinterpret_cast<const char*>(value->pixels.data()), value->pixels.size());
    }
    /** @brief Inspect backend support. @return Renderer capabilities. */
    RendererCapabilities capabilities() { return active().capabilities(); }
    /** @brief Inspect source credits. @return Latest attribution string. */
    std::string credit() {
        active();
        std::lock_guard lock(output_->mutex);
        return output_->credit;
    }

  private:
    void advance_geography(RendererIf& renderer) {
#ifdef EARTHFORGE_PY_STREAM
        if (stream_)
            stream_->advance(renderer, renderer.camera()->view());
#else
        (void)renderer;
#endif
    }
#ifdef EARTHFORGE_PY_STREAM
    std::unique_ptr<FeatureStream> stream_;
#endif
    void check_thread() const {
        if (owner_ != std::this_thread::get_id())
            throw std::runtime_error("Renderer must be used on its owning thread");
    }
    RendererIf& active() {
        check_thread();
        if (!renderer_)
            throw std::runtime_error("Renderer is closed");
        return *renderer_;
    }
    std::thread::id owner_;
    std::shared_ptr<Output> output_;
    std::unique_ptr<RendererIf> renderer_;
};
} // namespace earthforge::python

inline void bind_renderer(pybind11::module_& module) {
    namespace py = pybind11;
    using earthforge::python::Backend;
    using earthforge::python::Renderer;
    py::enum_<Backend>(module, "Backend")
        .value("MAPLIBRE", Backend::maplibre)
        .value("OSGEARTH", Backend::osgearth);
    using earthforge::python::Frame;
    py::class_<Frame, std::shared_ptr<Frame>>(module, "Frame", py::buffer_protocol())
        .def_property_readonly("viewport", [](const Frame& frame) { return frame.viewport; })
        .def_buffer([](Frame& frame) {
            return py::buffer_info(frame.pixels.data(), 1,
                                   py::format_descriptor<unsigned char>::format(), 1,
                                   {static_cast<py::ssize_t>(frame.pixels.size())}, {1}, true);
        });
    using earthforge::RendererCapabilities;
    py::class_<RendererCapabilities>(module, "RendererCapabilities")
        .def_readonly("styled_boundaries", &RendererCapabilities::styled_boundaries)
        .def_readonly("offscreen", &RendererCapabilities::offscreen)
        .def_readonly("headless", &RendererCapabilities::headless)
        .def_readonly("desktop_gl", &RendererCapabilities::desktop_gl)
        .def_readonly("open_gl_es", &RendererCapabilities::open_gl_es)
        .def_readonly("overlay_primitives", &RendererCapabilities::overlay_primitives)
        .def_readonly("entity_icons", &RendererCapabilities::entity_icons)
        .def_readonly("entity_labels", &RendererCapabilities::entity_labels)
        .def_readonly("geography", &RendererCapabilities::geography);
    py::class_<Renderer>(module, "Renderer")
        .def(py::init<Backend, const std::string&, const earthforge::MapCamera&>(),
             py::arg("backend"), py::arg("asset_root"), py::arg("view"))
        .def("close", &Renderer::close)
        .def("set_view", &Renderer::set_view)
        .def("view", &Renderer::view)
        .def("enable_geography", &Renderer::enable_geography)
        .def("geography_ready", &Renderer::geography_ready)
        .def("render", &Renderer::render, py::call_guard<py::gil_scoped_release>())
        .def("render_entities", &Renderer::render_entities)
        .def("submitted", &Renderer::submitted)
        .def("image", &Renderer::image)
        .def("frame", &Renderer::frame)
        .def("capabilities", &Renderer::capabilities)
        .def(
            "__enter__", [](Renderer& renderer) -> Renderer& { return renderer; },
            py::return_value_policy::reference_internal)
        .def("__exit__",
             [](Renderer& renderer, py::object, py::object, py::object) { renderer.close(); })
        .def("credit", &Renderer::credit);
}
