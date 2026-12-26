#pragma once
#include "earthforge/backends/native.hpp"
#include "earthforge/datasets/map_pack.hpp"

namespace earthforge::detail {
// Viewer-only extension. The resolved pack is borrowed during construction.
std::unique_ptr<RendererIf> asset_view(CreditSink, std::string, double, double, double, bool,
                                       MemoryProfile, bool, HeightConversion, double, bool,
                                       const MapPack*);
} // namespace earthforge::detail
