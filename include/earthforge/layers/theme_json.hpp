#pragma once
#include "earthforge/layers/theme.hpp"

namespace earthforge {
/** @brief Export versioned JSON with numeric RGB values. Requires the optional JSON adapter.
 * @param theme Value to serialize. @return UTF-8 JSON. */
std::string export_theme(const Theme& theme);
/** @brief Parse and validate an entire theme before publication. Throws on malformed input.
 * @param text Versioned JSON. @return Validated theme. */
Theme import_theme(std::string_view text);
} // namespace earthforge
