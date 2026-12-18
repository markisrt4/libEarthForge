#pragma once
#include "earthforge/interfaces/renderer_if.hpp"

#include <functional>

namespace earthforge {
/** @brief Framebuffer coordinate from the top left, positive down. */
struct ScreenPoint {
    double x_px; ///< Horizontal pixel coordinate.
    double y_px; ///< Vertical pixel coordinate.
};
/** @brief Projection to framebuffer pixels. Null denotes a clipped or occluded point. */
using ProjectPoint = std::function<std::optional<ScreenPoint>(GeographicPoint, double height_m)>;
/** @brief Owned identity and distance to the centerline of a hit. */
struct FeatureHit {
    Layer layer;        ///< Layer owning the feature.
    std::string id;     ///< Snapshot identity copied for safe retention.
    double distance_px; ///< Distance to marker center or line.
};

/** @brief Owned scene state for a single renderer thread. No background work. */
class Scene {
  public:
    /** @brief Access generic tracks. @return Scene-owned inventory. */
    Entities& entities() { return overlays_.entities(); }
    /** @brief Load a complete attributed layer before publication.
     * @param provider Borrowed synchronous data source.
     * @throws std::invalid_argument Invalid presentation data. Provider errors propagate.
     */
    void load_boundaries(BoundaryProviderIf& provider);
    /** @brief Remove geometry and its associated credit together. */
    void clear_boundaries();
    /** @brief Access current boundary state.
     * @return Borrowed layer valid until scene destruction.
     */
    const BoundaryLayer& boundaries() const noexcept { return boundaries_; }
    /** @brief Update or query validated dynamic state.
     * @return Borrowed layer valid until scene destruction.
     */
    Overlays& overlays() noexcept { return overlays_; }
    /** @brief Change layer order or visibility. @return Scene-owned layout. */
    LayerLayout& layout() noexcept { return layout_; }
    /** @brief Pick the frontmost visible primitive or boundary.
     * @param cursor Framebuffer coordinates.
     * @param project Projection matching the active frame.
     * @param tolerance_px Extra nonnegative pick radius.
     * @return Owned hit or no result.
     */
    std::optional<FeatureHit> pick(ScreenPoint cursor, const ProjectPoint& project,
                                   double tolerance_px = 0) const;
    /** @brief Pick and synchronize the current POI highlight.
     * @param cursor Framebuffer coordinates.
     * @param project Projection matching the active frame.
     * @return Frontmost feature, if any.
     */
    std::optional<FeatureHit> hover(ScreenPoint cursor, const ProjectPoint& project);
    /** @brief Submit current state to a borrowed renderer.
     * @param renderer Target on the calling thread.
     * @param viewport Framebuffer pixel dimensions.
     * @return False for unsupported content.
     */
    bool render(RendererIf& renderer, Viewport viewport) const;

  private:
    LayerLayout layout_;
    BoundaryLayer boundaries_;
    Overlays overlays_;
};
} // namespace earthforge
