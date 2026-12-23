#pragma once
#include "earthforge/geometry/polyline_geometry.hpp"
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace earthforge {
/** @brief Reference used by the source altitude. */
enum class AltitudeReference {
    ellipsoid,      ///< Height above the WGS84 ellipsoid.
    mean_sea_level, ///< Height relative to mean sea level.
    pressure,       ///< Pressure altitude.
    unknown         ///< Unspecified vertical reference.
};
/** @brief Reported height with explicit datum. */
struct EntityAltitude {
    double altitude_m;           ///< Metres relative to the declared datum.
    AltitudeReference reference; ///< Only ellipsoid heights drive globe elevation.
};
/** @brief Immutable top-down premultiplied sRGB RGBA8 artwork, north up. */
struct EntityIcon {
    unsigned width_px;              ///< Sprite width from 1 to 512 pixels.
    unsigned height_px;             ///< Sprite height from 1 to 512 pixels.
    std::vector<std::uint8_t> rgba; ///< Four bytes per pixel.
};
/** @brief WGS84 report. Attitude uses local north/east/down, clockwise heading,
 * nose up pitch and right side down roll. Times share a caller-defined monotonic epoch.
 */
struct Entity {
    std::string id;                         ///< Case-sensitive track identity.
    std::string icon;                       ///< Registered sprite key.
    std::string label;                      ///< Display text.
    GeographicPoint position{};             ///< Longitude then latitude in radians.
    std::optional<EntityAltitude> altitude; ///< Optional source height.
    std::optional<double> heading_rad;      ///< Clockwise rotation from north in radians.
    std::optional<double> pitch_rad;        ///< Nose-up rotation in radians.
    std::optional<double> roll_rad;         ///< Right-wing-down rotation in radians.
    double timestamp_s = 0;                 ///< Monotonic report time in seconds.
    double update_hz = 1;                   ///< Nominal report rate in hertz.
    int layer = 0;                          ///< Ascending draw priority within the entity group.
    bool visible = true;                    ///< Individual visibility.
    std::size_t history_limit = 0;          ///< Retained reports, zero disables automatic sampling.
};
/** @brief Interpolate matching reports, clamping outside the interval. No datum conversion.
 * @param a Earlier report. @param b Later report. @param time_s Display time.
 * @return Interpolated pose with discrete changes at the later timestamp.
 */
Entity interpolate_entity(const Entity& a, const Entity& b, double time_s);

/** @brief Owned, single-thread scene inventory. Mutations invalidate borrowed views. */
class Entities {
  public:
    /** @brief Current and previous report plus sampled presentation. */
    struct Track {
        Entity latest;                  ///< Most recent authoritative report.
        Entity display;                 ///< Sampled presentation pose.
        std::optional<Entity> previous; ///< Look-behind endpoint.
        Polyline history;               ///< Bounded displayed positions.
        bool automatic = false;         ///< Whether the final vertex follows the sampled pose.
        bool selected = false;          ///< Highlight state.
    };
    /** @brief Register unique artwork. @param key Unique icon name. @param image Owned
     * premultiplied pixels. @throws std::invalid_argument Invalid pixels or key. */
    void register_icon(std::string key, EntityIcon image);
    /** @brief Resolve registered artwork. @param key Sprite name. @return Shared pixels or null for
     * a circle. */
    std::shared_ptr<const EntityIcon> icon(const std::string& key) const;
    /** @brief Validate the whole batch before upsert. Reject duplicate IDs and stale times.
     * @param reports Borrowed reports copied during the call.
     */
    void update(std::span<const Entity> reports);
    /** @brief Sample all tracks at the given display time. @param time_s Monotonic seconds. */
    void sample(double time_s);
    /** @brief Replace history with an independently sampled, bounded WGS84 path.
     * @param id Track key. @param path Borrowed WGS84 points. @param limit Maximum tail length. */
    void set_history(const std::string& id, std::span<const GeographicPoint> path,
                     std::size_t limit);
    /** @brief Check nominal feed cadence. Unknown IDs are due immediately.
     * @param id Track key. @param time_s Current monotonic seconds. @return Whether due. */
    bool due(const std::string& id, double time_s) const;
    /** @brief Remove a track including history and selection. @param id Track key. @return Whether
     * present. */
    bool remove(const std::string& id) { return tracks_.erase(id) != 0; }
    /** @brief Clear tracks while preserving artwork and layer settings. */
    void clear() { tracks_.clear(); }
    /** @brief Highlight a known track. Unknown IDs throw std::out_of_range.
     * @param id Track key. @param on Whether highlighted. */
    void select(const std::string& id, bool on) { tracks_.at(id).selected = on; }
    /** @brief Change visibility of a known track. @param id Track key. @param on Whether shown. */
    void show(const std::string& id, bool on);
    /** @brief Toggle an entire logical layer without losing history.
     * @param layer Priority key. @param on Whether shown. */
    void show_layer(int layer, bool on) { layers_[layer] = on; }
    /** @brief Read effective layer visibility. @param layer Priority key. @return Whether shown. */
    bool visible(int layer) const { return !layers_.contains(layer) || layers_.at(layer); }
    /** @brief Inspect tracks. @return Borrowed inventory until mutation. */
    const auto& tracks() const { return tracks_; }

  private:
    std::map<std::string, Track> tracks_; ///< Owned tracks keyed by stable report ID.
    std::map<std::string, std::shared_ptr<const EntityIcon>>
        icons_;                  ///< Registered artwork shared with submitted primitives.
    std::map<int, bool> layers_; ///< Explicit visibility by priority. Missing layers are visible.
};
} // namespace earthforge
