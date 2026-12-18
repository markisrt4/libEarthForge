#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace earthforge {
/** @brief Semantic map groups independent of the native style format. */
enum class MapFeature { background, land, vegetation, water, freeway, primary, secondary,
                        residential, service, paths, rail, runways, boundaries, buildings,
                        labels, terrain, count };
/** @brief Independently resettable properties. */
enum class StyleProperty { color, opacity, width, visibility };
/** @brief Named palettes. TechForge restores the tuned pack defaults. */
enum class Palette { TechForge, Night, Daylight, Tactical, Minimal };
/** @brief Optional property overrides. Absent fields inherit the previous zoom stop. */
struct Paint {
    std::optional<std::uint32_t> rgb{}; ///< Packed straight sRGB 0xRRGGBB.
    std::optional<double> opacity{}; ///< Inclusive [0,1].
    std::optional<double> width_px{}; ///< Line width in logical pixels.
    std::optional<bool> visible{}; ///< Draw at this zoom.
    /** @brief Compare all fields. @param other Candidate. @return Exact equality. */
    bool operator==(const Paint& other) const = default;
};
/** @brief Supported native properties for one feature in the current style. */
struct StyleSupport {
    bool color = false, opacity = false, width = false, visibility = false; ///< Supported properties.
    /** @brief Check every requested field, including explicit zero and false.
     * @param p Requested fields. @return True if all are supported. */
    bool accepts(const Paint& p) const {
        return (!p.rgb || color) && (!p.opacity || opacity) &&
               (!p.width_px || width) && (!p.visible || visibility);
    }
};
/** @brief Stable serialization and UI names in feature order. */
inline constexpr std::array<std::string_view,static_cast<unsigned>(MapFeature::count)> feature_names{
    "background","land","vegetation","water","freeway","primary","secondary","residential",
    "service","paths","rail","runways","boundaries","buildings","labels","terrain"};
/** @brief Value-owned theme. Use a copy to stage edits before publishing on the render thread. */
class Theme {
public:
    /** @brief Construct a named preset. @param palette Built-in choice. @return Editable theme. */
    static Theme preset(Palette palette);
    /** @brief Merge supplied properties at an inclusive zoom threshold.
     * @param feature Target group. @param value Overrides. @param zoom Inclusive level.
     * @throws std::invalid_argument Invalid feature, color, opacity, width or zoom.
     */
    void set(MapFeature feature, Paint value, double zoom = 0);
    /** @brief Remove all overrides for a group. @param feature Group to restore. */
    void reset(MapFeature feature) { rules_.erase(feature); }
    /** @brief Restore one native property across all zoom levels.
     * @param feature Semantic feature. @param property Field to remove.
     */
    void reset(MapFeature feature, StyleProperty property);
    /** @brief Restore all native defaults. */
    void reset() { rules_.clear(); }
    /** @brief Resolve cumulative step changes at the specified map zoom.
     * @param feature Target group. @param zoom Current level. @return Effective overrides. */
    Paint resolve(MapFeature feature, double zoom) const;
    /** @brief Inspect rules. @return Ordered stops borrowed until mutation. */
    const auto& rules() const { return rules_; }
    /** @brief Compare all stops. @param other Candidate. @return Exact equality. */
    bool operator==(const Theme& other) const = default;
private:
    std::map<MapFeature,std::map<double,Paint>> rules_;
};
}
