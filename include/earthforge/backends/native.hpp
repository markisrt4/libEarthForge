#pragma once
#include "earthforge/backends/memory_profile.hpp"
#include "earthforge/datasets/terrain_pack.hpp"
#include "earthforge/interfaces/renderer_if.hpp"
#include <functional>
#include <memory>
#include <span>
#include <string_view>

namespace earthforge {
/** @brief Synchronously publish visible credit, empty to clear. Copy before returning. */
using CreditSink = std::function<void(std::string_view)>;
/** @brief Borrow tightly packed premultiplied RGBA8 until the callback returns. */
using ImageSink = std::function<void(Viewport, std::span<const unsigned char>)>;

/** @brief Create an offline MapLibre renderer on a dedicated run-loop thread.
 * @param credit Required host attribution display.
 * @param image Required output receiver.
 * @param base_style Optional local style from open_map_pack.
 * @return Headless backend owned and destroyed on this thread.
 */
std::unique_ptr<RendererIf> make_maplibre(CreditSink credit, ImageSink image,
                                          std::string base_style = {});
/** @brief Host-owned GL window callbacks; all calls occur on the renderer thread.
 * The host context and window must outlive the renderer. Activation must throw on failure.
 */
struct MapWindow {
    std::function<void()> activate;         ///< Activate the host GL context.
    std::function<void()> deactivate;       ///< Release the active GL context.
    std::function<void()> swap;             ///< Present the completed frame.
    std::function<void*(const char*)> proc; ///< Resolve a GL function by name.
};
/** @brief Experimental direct window renderer; no CPU image transfer.
 * @param credit Required host attribution display.
 * @param window Host-owned GL context and presentation callbacks.
 * @param base_style Optional local style from open_map_pack.
 * @return Renderer using the host-owned window and GL context.
 */
std::unique_ptr<RendererIf> make_maplibre_window(CreditSink credit, MapWindow window,
                                                 std::string base_style = {});
/** @brief Create an osgEarth window on the calling thread.
 * @param credit Required host attribution display.
 * @param embedded Use a current host GL context. Host presents each frame and outlives the
 * renderer.
 * @return Renderer owning its viewer and map node.
 */
std::unique_ptr<RendererIf> make_osgearth(CreditSink credit, bool embedded = false);
/** @brief Open a caller-selected osgEarth scene.
 * @param credit Host attribution callback.
 * @param scene_path Local .earth scene to load.
 * @param embedded Use a current host GL context that outlives this renderer.
 * @return Renderer owning the loaded scene and viewer.
 */
std::unique_ptr<RendererIf> make_osgearth_scene(CreditSink credit, std::string scene_path,
                                                bool embedded = false);
/** @brief Open one budget-selected installed imagery source.
 * @param credit Host attribution callback.
 * @param root Installed asset root.
 * @param latitude Initial latitude in degrees.
 * @param longitude Initial longitude in degrees.
 * @param zoom Initial map zoom.
 * @param embedded Host owns graphics context.
 * @param profile Startup resource policy.
 * @param enable_terrain Enable installed elevation packs.
 * @param convert Explicit conversion for non-ellipsoid heights.
 * @param exaggeration Visual elevation multiplier between 1 and 10.
 * @param relative_terrain Explicit approximate visual relief, not verified ellipsoid heights.
 * @return Renderer retaining prepared imagery for its lifetime.
 */
std::unique_ptr<RendererIf>
make_osgearth_assets(CreditSink credit, std::string root, double latitude, double longitude,
                     double zoom, bool embedded = false, MemoryProfile profile = {},
                     bool enable_terrain = false, HeightConversion convert = {},
                     double exaggeration = 1.0, bool relative_terrain = false);
/** @brief Create a Cesium Native WGS84 globe with OpenSceneGraph drawing.
 * @param credit Required host attribution display.
 * @param embedded Use a current host GL context. Host presents each frame and outlives the
 * renderer.
 * @return Renderer owning its viewer and ellipsoid mesh.
 */
std::unique_ptr<RendererIf> make_cesium_native(CreditSink credit, bool embedded = false);
} // namespace earthforge
