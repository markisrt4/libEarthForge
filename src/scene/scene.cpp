#include "earthforge/scene/scene.hpp"

namespace earthforge {
void Scene::load_boundaries(BoundaryProviderIf& provider) { boundaries_.replace(provider.load()); }
void Scene::clear_boundaries() { boundaries_ = {}; }
bool Scene::render(RendererIf& renderer, Viewport viewport) const {
    return renderer.render(viewport, &boundaries_, &overlays_, layout_);
}
} // namespace earthforge
