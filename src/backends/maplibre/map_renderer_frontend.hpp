// SPDX-FileCopyrightText: 2026 Mark G. Russell
// SPDX-License-Identifier: MIT

#pragma once

#include <mbgl/map/map.hpp>
#include <mbgl/renderer/renderer_frontend.hpp>

#include <memory>

namespace mbgl {

class Renderer;
class RendererObserver;
class UpdateParameters;

} // namespace mbgl

#include <functional>
namespace mbgl::gfx {
class RendererBackend;
}
namespace earthforge {

/**
 * @brief Connects MapLibre rendering updates to a host graphics context.
 *
 * MapLibre submits immutable update parameters through update(); the view is
 * invalidated and render() consumes the latest update in the GLFW event loop.
 */
class MapRendererFrontend : public mbgl::RendererFrontend {
  public:
    /**
     * @brief Construct a frontend that owns a MapLibre renderer.
     * @param renderer Renderer used to draw MapLibre frames.
     * @param backend Borrowed graphics backend that outlives this frontend.
     * @param invalidate Schedule drawing on the host event loop.
     */
    MapRendererFrontend(std::unique_ptr<mbgl::Renderer> renderer,
                        mbgl::gfx::RendererBackend& backend, std::function<void()> invalidate);

    /** @brief Destroy the frontend and its renderer. */
    ~MapRendererFrontend() override;

    /** @brief Release the owned renderer. */
    void reset() override;

    /** @brief Install the renderer observer. @param observer Borrowed receiver. */
    void setObserver(mbgl::RendererObserver& observer) override;

    /** @brief Schedule the latest frame. @param params Shared map update. */
    void update(std::shared_ptr<mbgl::UpdateParameters> params) override;

    /** @brief Access scheduling. @return Scheduler borrowed from the backend. */
    const mbgl::TaggedScheduler& getThreadPool() const override;

    /** @brief Render the most recently submitted update, when one exists. */
    void render();

    /** @brief Access the live renderer before reset. @return Borrowed renderer. */
    mbgl::Renderer* getRenderer();

  private:
    mbgl::gfx::RendererBackend& backend; ///< Borrowed context for renderer work.
    std::function<void()> invalidate;    ///< Host redraw request.

    std::unique_ptr<mbgl::Renderer> renderer; ///< Native renderer until reset.

    std::shared_ptr<mbgl::UpdateParameters> updateParameters; ///< Latest pending map update.
};

} // namespace earthforge
