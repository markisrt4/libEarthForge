#pragma once
#include "earthforge/datasets/catalog.hpp"
#include <stdexcept>
#include <utility>

namespace earthforge {
/** @brief Resource lifecycle phase, including outstanding backend work. */
enum class ResidencyPhase { loading, resident, releasing };

/** @brief Serialized resource accounting. Backend owns actual resources.
 * All calls must occur on one coordinator thread. Completion notifications
 * must be delivered exactly once, after backend ownership has ended on failure
 * or release. A releasing identity cannot be admitted again until acknowledged.
 */
class Residency {
  public:
    /** @brief Establish an estimated resource budget.
     * @param budget Maximum accounted bytes.
     */
    explicit Residency(std::uint64_t budget) : budget_(budget) {}

    /** @brief Reserve capacity before starting backend work.
     * @param asset Catalog metadata.
     * @return True if a new reservation was made.
     */
    bool admit(const Dataset& asset) {
        if (asset.id.empty() || asset.decoded_bytes == 0 || asset.decoded_bytes > budget_ - used_ ||
            entries_.contains(asset.id))
            return false;
        entries_.emplace(asset.id, Entry{asset.decoded_bytes, ResidencyPhase::loading});
        used_ += asset.decoded_bytes;
        return true;
    }

    /** @brief Acknowledge successful loading.
     * @param id Resource identity.
     * @return True if resource may be presented; false if release was requested.
     */
    bool loaded(const std::string& id) {
        auto& entry = entries_.at(id);
        if (entry.phase == ResidencyPhase::releasing)
            return false;
        if (entry.phase != ResidencyPhase::loading)
            throw std::logic_error("Unexpected load completion");
        entry.phase = ResidencyPhase::resident;
        return true;
    }

    /** @brief Mark a resource for cancellation or eviction.
     * @param id Resource identity.
     * @return True if backend release must be initiated.
     */
    bool release(const std::string& id) {
        auto it = entries_.find(id);
        if (it == entries_.end() || it->second.phase == ResidencyPhase::releasing)
            return false;
        it->second.phase = ResidencyPhase::releasing;
        return true;
    }

    /** @brief Return capacity after failed loading or completed release.
     * @param id Resource identity; backend must no longer own any resource.
     */
    void retired(const std::string& id) {
        const auto it = entries_.find(id);
        if (it == entries_.end() || it->second.phase == ResidencyPhase::resident)
            throw std::logic_error("Unexpected resource retirement");
        used_ -= it->second.bytes;
        entries_.erase(it);
    }

    /** @brief Query current lifecycle phase.
     * @param id Resource identity.
     * @return Phase, or null if no reservation exists.
     */
    std::optional<ResidencyPhase> phase(const std::string& id) const {
        const auto it = entries_.find(id);
        if (it == entries_.end())
            return std::nullopt;
        return it->second.phase;
    }

    /** @brief Inspect resource accounting. @return Estimated bytes including releases. */
    std::uint64_t used_bytes() const noexcept { return used_; }

    /** @brief Inspect resource budget. @return Configured estimated byte limit. */
    std::uint64_t budget_bytes() const noexcept { return budget_; }

  private:
    /// Reserved resource size and current lifecycle phase.
    struct Entry {
        std::uint64_t bytes;
        ResidencyPhase phase;
    };
    std::map<std::string, Entry> entries_;
    std::uint64_t budget_;
    std::uint64_t used_ = 0;
};
} // namespace earthforge
