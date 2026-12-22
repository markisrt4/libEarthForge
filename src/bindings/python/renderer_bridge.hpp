#pragma once
#include "earthforge/backends/asset_renderer.hpp"
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <mutex>
#include <thread>

namespace earthforge::python {
namespace py = pybind11;
enum class Backend { maplibre, osgearth };

struct Output {
    std::mutex mutex;
    std::vector<unsigned char> pixels;
    std::string credit;
};

class Renderer {
  public:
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
            auto image = [out = output_](Viewport, std::span<const unsigned char> pixels) {
                std::lock_guard lock(out->mutex);
                out->pixels.assign(pixels.begin(), pixels.end());
            };
            if (root.empty()) renderer_ = make_maplibre(credit, image);
#if defined(EARTHFORGE_PY_ASSETS)
            else renderer_ = make_maplibre_assets(options, credit, image);
#endif
            break;
        }
#else
            break;
#endif
        case Backend::osgearth:
#if defined(EARTHFORGE_PY_OSGEARTH)
            if (root.empty()) renderer_ = make_osgearth(credit);
            else renderer_ = make_globe_assets(options, credit);
#endif
            break;
        }
        if (!renderer_) throw std::runtime_error("Requested backend or asset support unavailable");
        if (!renderer_->camera() || !renderer_->camera()->set_view(view))
            throw std::runtime_error("Initial camera rejected");
    }
    ~Renderer() {
        // Never destroy a graphics backend on a foreign thread.
        // Explicit close on the owner is required before transferring ownership.
        if (renderer_ && owner_ != std::this_thread::get_id()) std::terminate();
    }
    void close() {
        check_thread();
        renderer_.reset();
    }
    bool set_view(const MapCamera& view) { return active().camera()->set_view(view); }
    MapCamera view() { return active().camera()->view(); }
    bool render(Viewport viewport) { return active().render(viewport); }
    std::uint64_t submitted() { return active().statistics().submitted; }
    py::bytes image() {
        active();
        std::lock_guard lock(output_->mutex);
        return py::bytes(reinterpret_cast<const char*>(output_->pixels.data()),
                         output_->pixels.size());
    }
    std::string credit() {
        active();
        std::lock_guard lock(output_->mutex);
        return output_->credit;
    }
  private:
    void check_thread() const {
        if (owner_ != std::this_thread::get_id())
            throw std::runtime_error("Renderer must be used on its owning thread");
    }
    RendererIf& active() {
        check_thread();
        if (!renderer_) throw std::runtime_error("Renderer is closed");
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
    py::class_<Renderer>(module, "Renderer")
        .def(py::init<Backend, const std::string&, const earthforge::MapCamera&>(),
             py::arg("backend"), py::arg("asset_root"), py::arg("view"))
        .def("close", &Renderer::close)
        .def("set_view", &Renderer::set_view)
        .def("view", &Renderer::view)
        .def("render", &Renderer::render, py::call_guard<py::gil_scoped_release>())
        .def("submitted", &Renderer::submitted)
        .def("image", &Renderer::image)
        .def("credit", &Renderer::credit);
}
