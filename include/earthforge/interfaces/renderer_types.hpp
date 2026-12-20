#pragma once
#include "earthforge/diagnostics/render_statistics.hpp"
#include "earthforge/geography/feature_model.hpp"
#include "earthforge/interfaces/camera_if.hpp"
#include "earthforge/layers/boundary_layer.hpp"
#include "earthforge/layers/theme.hpp"
#include "earthforge/scene/overlay_primitives.hpp"
#include <cstdint>

namespace earthforge {
/** @brief Output dimensions in framebuffer pixels. */
struct Viewport {
    std::uint32_t width_px;  ///< Framebuffer width.
    std::uint32_t height_px; ///< Framebuffer height.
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
    bool geography = false;          ///< Accepts shared geographic snapshots.
};
} // namespace earthforge
