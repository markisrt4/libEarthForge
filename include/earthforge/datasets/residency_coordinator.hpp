#pragma once
#include "earthforge/datasets/residency.hpp"
#include "earthforge/datasets/residency_plan.hpp"
#include <algorithm>
#include <set>

namespace earthforge {
/** @brief Reconcile desired geographic resources with outstanding reservations.
 * Serialize calls with backend completion notifications. Dispatch each returned
 * command exactly once; acknowledge failures and releases through Residency.
 */
class ResidencyCoordinator {
  public:
    /** @brief Plan changes without assuming immediate resource destruction.
     * @param residency Shared resource accounting.
     * @param catalog Source metadata.
     * @param kind Category managed by this coordinator.
     * @param request Current geographic view and selection limits.
     * @return Owned backend commands, with reservations already updated.
     */
    ResidencyPlan reconcile(Residency& residency, const Catalog& catalog,
                            DatasetKind kind, AssetSelection request) {
        request.budget_bytes = std::min(request.budget_bytes, residency.budget_bytes());
        const auto desired = catalog.select(kind, request);
        ResidencyPlan plan;
        // Keep visible imagery during preparation. When the budget cannot
        // overlap both sets, reclaim one stale reservation at a time.
        bool waiting = false;
        bool progress = false;
        const auto free_bytes = residency.budget_bytes() - residency.used_bytes();
        for (const auto* asset : desired) {
            const auto phase = residency.phase(asset->id);
            waiting |= phase != ResidencyPhase::resident;
            progress |= phase == ResidencyPhase::loading ||
                        (!phase && asset->decoded_bytes <= free_bytes);
        }
        std::vector<std::string> retained;
        // Only release resources previously admitted by this coordinator.
        for (auto it = managed_.begin(); it != managed_.end();) {
            if (!residency.phase(*it)) {
                it = managed_.erase(it);
                continue;
            }
            const bool keep = std::any_of(desired.begin(), desired.end(),
                                          [&](const Dataset* asset) { return asset->id == *it; });
            const auto phase = residency.phase(*it);
            progress |= phase == ResidencyPhase::releasing;
            if (!keep && waiting && kind == DatasetKind::imagery &&
                phase == ResidencyPhase::resident) {
                const auto& b = *catalog.at(*it).coverage;
                const auto& v = request.visible;
                if (b.west < v.east && b.east > v.west && b.south < v.north && b.north > v.south) {
                    retained.push_back(*it);
                    ++it;
                    continue;
                }
            }
            if (!keep && residency.release(*it))
                plan.release.push_back(*it);
            ++it;
        }
        // Bound transitional coverage to one previous working set even
        // during continuous camera movement or repeated preparation failures.
        while (retained.size() > request.max_assets) {
            residency.release(retained.back());
            plan.release.push_back(retained.back());
            retained.pop_back();
        }
        if (!progress && plan.release.empty() && !retained.empty() &&
            (request.fallback_id.empty() ||
             residency.phase(request.fallback_id) == ResidencyPhase::resident)) {
            residency.release(retained.front());
            plan.release.push_back(retained.front());
        }
        for (const auto* asset : desired) {
            if (residency.admit(*asset)) {
                managed_.insert(asset->id);
                plan.load.push_back(*asset);
            }
        }
        return plan;
    }

  private:
    std::set<std::string> managed_;
};
} // namespace earthforge
