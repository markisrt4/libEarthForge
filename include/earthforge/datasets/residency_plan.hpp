#pragma once
#include "earthforge/datasets/catalog.hpp"

namespace earthforge {
/** @brief Backend commands produced by one working-set reconciliation. */
struct ResidencyPlan {
    std::vector<std::string> release; ///< Cancel or retire these identities.
    std::vector<Dataset> load;        ///< Start loading these reserved resources.
};
} // namespace earthforge
