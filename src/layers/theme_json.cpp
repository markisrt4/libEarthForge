#include "earthforge/layers/theme_json.hpp"
#include <algorithm>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace earthforge {
/** @brief JSON representation used for theme serialization. */
using Json = nlohmann::json;
std::string export_theme(const Theme& theme) {
    Json rules = Json::array();
    for (const auto& [feature, stops] : theme.rules())
        for (const auto& [z, p] : stops) {
            Json row{{"feature", std::string(feature_names.at(static_cast<unsigned>(feature)))},
                     {"zoom", z}};
            if (p.rgb)
                row["rgb"] = *p.rgb;
            if (p.opacity)
                row["opacity"] = *p.opacity;
            if (p.width_px)
                row["width_px"] = *p.width_px;
            if (p.visible)
                row["visible"] = *p.visible;
            rules.push_back(std::move(row));
        }
    return Json{{"version", 1}, {"rules", rules}}.dump();
}
Theme import_theme(std::string_view text) {
    const auto doc = Json::parse(text.begin(), text.end());
    if (!doc.is_object() || doc.size() != 2 || doc.at("version") != 1 ||
        !doc.at("rules").is_array())
        throw std::invalid_argument("Invalid theme schema");
    Theme theme;
    for (const auto& row : doc.at("rules")) {
        const auto name = row.at("feature").get<std::string>();
        const auto it = std::find(feature_names.begin(), feature_names.end(), name);
        if (it == feature_names.end() || !row.at("zoom").is_number())
            throw std::invalid_argument("Invalid feature or zoom");
        const auto f = static_cast<MapFeature>(it - feature_names.begin());
        const double z = row.at("zoom").get<double>();
        Paint p;
        for (const auto& [key, v] : row.items()) {
            if (key == "feature" || key == "zoom")
                continue;
            if (key == "rgb" && v.is_number_unsigned() && v.get<std::uint64_t>() <= 0xffffff)
                p.rgb = v.get<unsigned>();
            else if (key == "opacity" && v.is_number())
                p.opacity = v.get<double>();
            else if (key == "width_px" && v.is_number())
                p.width_px = v.get<double>();
            else if (key == "visible" && v.is_boolean())
                p.visible = v.get<bool>();
            else
                throw std::invalid_argument("Invalid theme field");
        }
        if (p == Paint{} || (theme.rules().contains(f) && theme.rules().at(f).contains(z)))
            throw std::invalid_argument("Empty or duplicate theme stop");
        theme.set(f, p, z);
    }
    return theme;
}
} // namespace earthforge
