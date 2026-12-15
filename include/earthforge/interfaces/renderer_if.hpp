#pragma once
#include "earthforge/interfaces/camera_if.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include "earthforge/scene/overlay_primitives.hpp"
#include <cstdint>

namespace earthforge {
/** @brief Output dimensions in framebuffer pixels. */
struct Viewport {
    std::uint32_t width_px; ///< Framebuffer width.
    std::uint32_t height_px; ///< Framebuffer height.
};

/** @brief Supported presentation features and graphics context families. */
struct RendererCapabilities {
    bool styled_boundaries = false; ///< Can draw attributed paths with semantic strokes.
    bool offscreen = false; ///< Can render outside a visible window.
    bool headless = false; ///< Can run without a host window.
    bool desktop_gl = false; ///< Supports desktop OpenGL.
    bool open_gl_es = false; ///< Supports OpenGL ES.
    bool overlay_primitives = false; ///< Supports dynamic lines and markers.
};

/** @brief Synchronous frame submission on the renderer's owning thread.
 * Construct a ready backend with its native context. Destroy it on that
 * thread before releasing host resources. Implementations own and drain
 * outstanding native work at destruction. No caller cancellation is needed.
 */
class RendererIf {
public:
    /** @brief Shut down the backend and release its resources. */
    virtual ~RendererIf();

    /** @brief Query support for this backend configuration.
     * @return Capability flags stable for the renderer lifetime.
     */
    virtual RendererCapabilities capabilities() const noexcept = 0;

    /** @brief Query support for map camera control.
     * @return Borrowed camera valid until renderer destruction, or null if unsupported.
     */
    virtual CameraIf* camera() noexcept = 0;

    /** @brief Submit one frame using the current camera.
     * @param viewport Nonzero output dimensions in pixels.
     * @param boundaries Borrowed for this call only. Null or empty clears the overlay.
     * @param overlays Borrowed route, aircraft, POI and vehicle state, null to clear.
     * @return False if unsupported, without submitting a partial frame.
     * @throws std::invalid_argument Zero viewport dimension.
     */
    bool render(Viewport viewport, const BoundaryLayer* boundaries = nullptr,
                const Overlays* overlays = nullptr);

private:
    /** @brief Submit a supported frame with common strokes and visible attribution.
     * @param viewport Validated output size.
     * @param boundaries Nonempty snapshot borrowed for this call, or null to clear.
     * @param primitives Ordered borrowed line and marker data.
     * @return True if submitted, false if the backend cannot support the request.
     */
    virtual bool submit_frame(Viewport viewport, const BoundarySnapshot* boundaries,
                              std::span<const OverlayPrimitive> primitives) = 0;
};
}
