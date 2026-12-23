#pragma once
#include "earthforge/diagnostics/render_statistics.hpp"
#include "earthforge/geography/geography_fwd.hpp"
#include "earthforge/interfaces/camera_if.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include "earthforge/layers/theme.hpp"
#include "earthforge/scene/overlay_primitives.hpp"
#include <cstdint>
#include <optional>
#include <string>

namespace earthforge {
/** @brief Output dimensions in framebuffer pixels. */
struct Viewport {
    std::uint32_t width_px;  ///< Framebuffer width.
    std::uint32_t height_px; ///< Framebuffer height.
};

/** @brief Framebuffer coordinate from the top left, positive down. */
struct ScreenPoint {
    double x_px; ///< Horizontal framebuffer coordinate.
    double y_px; ///< Vertical framebuffer coordinate.
};

/** @brief Supported presentation features and graphics context families. */
struct RendererCapabilities {
    bool styled_boundaries = false;  ///< Can draw attributed paths with semantic strokes.
    bool offscreen = false;          ///< Can render outside a visible window.
    bool headless = false;           ///< Can run without a host window.
    bool desktop_gl = false;         ///< Supports desktop OpenGL.
    bool open_gl_es = false;         ///< Supports OpenGL ES.
    bool overlay_primitives = false; ///< Supports dynamic lines and markers.
    bool entity_icons = false;       ///< Supports custom artwork instead of fallback points.
    bool entity_labels = false;      ///< Has a glyph source for entity captions.
    bool raster_overlays = false;    ///< Supports dynamic raster tile layers.
    bool geography = false;          ///< Accepts shared geographic snapshots.
};

/** @brief Independent raster tile presentation request. */
struct RasterOverlay {
    std::string id;              ///< Stable layer identity.
    std::string tile_url;        ///< XYZ tile URL template.
    bool enabled = false;        ///< Whether visible.
    double opacity = 0.65;       ///< Coverage multiplier.
    unsigned maximum_zoom = 22;  ///< Maximum source tile level.
    std::int64_t frame_time = 0; ///< Opaque source frame timestamp.
    /** @brief Compare all overlay request fields.
     * @param other Overlay request to compare.
     * @return True when all fields match.
     */
    bool operator==(const RasterOverlay& other) const = default;
};

/** @brief Native geographic layer state, copied on the renderer thread. */
struct NativeLayerState {
    unsigned index;   ///< Zero-based scene-local layer index.
    std::string name; ///< Display name supplied by the backend.
    bool visible;     ///< Current layer visibility.
    bool toggleable;  ///< Whether visibility can be changed.
};

/** @brief Scene-specific visual terrain controls.
 * Missing values mean unsupported.
 * Exaggeration never changes source elevation samples.
 */
struct TerrainPresentation {
    std::optional<bool> elevation_visible;      ///< Visual elevation state.
    std::optional<double> exaggeration;         ///< Current dimensionless scale.
    std::optional<double> minimum_exaggeration; ///< Minimum supported scale.
    std::optional<double> maximum_exaggeration; ///< Maximum supported scale.
};

/** @brief Camera and terrain heights at the eye in WGS84 ellipsoid metres. */
struct SurfaceReadout {
    double altitude_m;              ///< Camera altitude.
    std::optional<double> mesh_m;   ///< Rendered mesh height, when available.
    std::optional<double> source_m; ///< Source elevation, when available.
    double exaggeration;            ///< Visual elevation multiplier.
};

} // namespace earthforge
