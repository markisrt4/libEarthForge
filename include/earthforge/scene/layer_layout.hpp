#pragma once
#include <array>
#include <cstddef>

namespace earthforge {
/** @brief Independently composited presentation groups. */
enum class Layer {
    boundaries,
    route,
    pois,
    entities,
    foreground,
    aircraft = entities,
    vehicle = foreground
};
/** @brief Back-to-front order and persistent visibility. */
class LayerLayout {
  public:
    /** @brief Change visibility without dropping data.
     * @param layer Target layer.
     * @param enabled Whether to draw and pick it.
     */
    void show(Layer layer, bool enabled) { visible_.at(static_cast<std::size_t>(layer)) = enabled; }
    /** @brief Inspect visibility. @param layer Layer key. @return True if enabled. */
    bool visible(Layer layer) const { return visible_.at(static_cast<std::size_t>(layer)); }
    /** @brief Replace the complete drawing order.
     * @param order Permutation from back to front.
     * @throws std::invalid_argument Invalid or duplicate key.
     */
    void reorder(std::array<Layer, 5> order);
    /** @brief Inspect stacking. @param layer Layer key. @return Zero-based position. */
    std::size_t rank(Layer layer) const;

  private:
    std::array<Layer, 5> order_{Layer::boundaries, Layer::route, Layer::pois, Layer::entities,
                                Layer::foreground}; ///< Back-to-front group permutation.
    std::array<bool, 5> visible_{true, true, true, true,
                                 true}; ///< Visibility indexed by layer identity.
};
} // namespace earthforge
