// SPDX-FileCopyrightText: 2026 Mark G. Russell
// SPDX-License-Identifier: MIT

#include "map_renderer_frontend.hpp"

#include <mbgl/gfx/backend_scope.hpp>
#include <mbgl/gfx/renderer_backend.hpp>
#include <mbgl/renderer/renderer.hpp>
#include <mbgl/util/instrumentation.hpp>

#include <cassert>
#include <utility>

namespace earthforge {

MapRendererFrontend::MapRendererFrontend(std::unique_ptr<mbgl::Renderer> renderer_,
                                         mbgl::gfx::RendererBackend& backend_,
                                         std::function<void()> invalidate_)
    : backend(backend_), invalidate(std::move(invalidate_)), renderer(std::move(renderer_)) {
    assert(invalidate);
}

MapRendererFrontend::~MapRendererFrontend() = default;

void MapRendererFrontend::reset() {
    assert(renderer);
    renderer.reset();
}

void MapRendererFrontend::setObserver(mbgl::RendererObserver& observer) {
    assert(renderer);
    renderer->setObserver(&observer);
}

void MapRendererFrontend::update(std::shared_ptr<mbgl::UpdateParameters> params) {
    updateParameters = std::move(params);

    invalidate();
}

const mbgl::TaggedScheduler& MapRendererFrontend::getThreadPool() const {
    return backend.getThreadPool();
}

void MapRendererFrontend::render() {
    MLN_TRACE_FUNC();

    assert(renderer);

    if (!updateParameters) {
        return;
    }

    // Deferred redraws must activate the host graphics context themselves.
    mbgl::gfx::BackendScope guard{backend, mbgl::gfx::BackendScope::ScopeType::Explicit};

    auto updateParameters_ = updateParameters;

    renderer->render(updateParameters_);
}

mbgl::Renderer* MapRendererFrontend::getRenderer() {
    assert(renderer);
    return renderer.get();
}

} // namespace earthforge
