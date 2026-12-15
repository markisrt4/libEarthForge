#pragma once
#include "earthforge/interfaces/renderer_if.hpp"

namespace earthforge {
/** @brief Owned scene state for a single renderer thread. No background work. */
class Scene {
public:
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
    /** @brief Submit current state to a borrowed renderer.
     * @param renderer Target on the calling thread.
     * @param viewport Framebuffer pixel dimensions.
     * @return False for unsupported content.
     */
    bool render(RendererIf& renderer, Viewport viewport) const;
private:
    BoundaryLayer boundaries_;
    Overlays overlays_;
};
}
