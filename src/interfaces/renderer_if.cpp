#include "earthforge/interfaces/renderer_if.hpp"
#include <stdexcept>

namespace earthforge {
RendererIf::~RendererIf() = default;

bool RendererIf::render(Viewport viewport, const BoundaryLayer* boundaries) {
    if (!viewport.width_px || !viewport.height_px)
        throw std::invalid_argument("Empty renderer viewport");
    const auto* snapshot = boundaries ? &boundaries->snapshot() : nullptr;
    if (snapshot && snapshot->regions.empty()) snapshot = nullptr;
    if (snapshot && !capabilities().styled_boundaries) return false;
    return submit_frame(viewport, snapshot);
}
}
