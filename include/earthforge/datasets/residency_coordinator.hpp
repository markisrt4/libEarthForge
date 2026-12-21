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
        // Only release resources previously admitted by this coordinator.
        for (auto it = managed_.begin(); it != managed_.end();) {
            if (!residency.phase(*it)) {
                it = managed_.erase(it);
                continue;
            }
            const bool keep = std::any_of(desired.begin(), desired.end(),
                                          [&](const Dataset* asset) { return asset->id == *it; });
            if (!keep && residency.release(*it))
                plan.release.push_back(*it);
            ++it;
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
