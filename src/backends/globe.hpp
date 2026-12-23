#pragma once
#include "earthforge/backends/native.hpp"
#include "surface.hpp"
#include <osg/Group>

namespace earthforge::detail {
/// Optional terrain integration callbacks for the globe renderer.
struct TerrainHooks {
    std::function<Surface(GeographicPoint, unsigned)>
        sample;                                 ///< Query terrain at a point and detail level.
    std::function<TerrainPresentation()> state; ///< Inspect terrain presentation state.
    std::function<void(double)> change;         ///< Change terrain exaggeration.
    std::function<void()> cancel;               ///< Cancel outstanding terrain work.
};
/** @brief Convert geodetic coordinates and ellipsoid height to Earth-centered metres. */
using Project = osg::Vec3d (*)(GeographicPoint, double height_m);
/** @brief Construct the shared globe renderer.
 * @param credit Attribution receiver.
 * @param surface Retained globe node.
 * @param project Backend projection.
 * @param embedded Host owns the current graphics context and swaps frames.
 * @param modern_gl Enable modern OpenGL state handling.
 * @param toggle Optional native layer visibility callback.
 * @param layers Optional native layer enumeration callback.
 * @param update Optional render-thread camera update callback.
 * @param elevation Optional nonblocking terrain height query.
 * @return A renderer owned by the calling thread.
 */
std::unique_ptr<RendererIf> globe(CreditSink credit, osg::ref_ptr<osg::Node> surface,
                                  Project project, bool embedded, bool modern_gl = false,
                                  std::function<bool(unsigned)> toggle = {},
                                  std::function<std::vector<NativeLayerState>()> layers = {},
                                  std::function<void(const MapCamera&, Viewport)> update = {},
                                  TerrainHooks elevation = {});
} // namespace earthforge::detail
