#include "earthforge/scene/entities.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <unordered_set>

namespace earthforge {
namespace {
constexpr double pi = std::numbers::pi;
/** @brief Reject malformed reports before updating a track.
 * @param e WGS84 report with monotonic time in seconds.
 * @throws std::invalid_argument Invalid identity, position, attitude, height or timing.
 */
void validate(const Entity& e) {
    if (e.id.empty() || !valid_point(e.position) || !std::isfinite(e.timestamp_s) ||
        !std::isfinite(e.update_hz) || e.update_hz <= 0 ||
        (e.heading_rad && !std::isfinite(*e.heading_rad)) ||
        (e.roll_rad && !std::isfinite(*e.roll_rad)) ||
        (e.pitch_rad && !(std::abs(*e.pitch_rad) <= pi / 2)) ||
        (e.altitude && (!std::isfinite(e.altitude->altitude_m) ||
                        e.altitude->reference < AltitudeReference::ellipsoid ||
                        e.altitude->reference > AltitudeReference::unknown)))
        throw std::invalid_argument("Invalid entity report");
}
} // namespace
Entity interpolate_entity(const Entity& a, const Entity& b, double time_s) {
    validate(a);
    validate(b);
    if (a.id != b.id || b.timestamp_s < a.timestamp_s || !std::isfinite(time_s))
        throw std::invalid_argument("Invalid entity interval");
    if (time_s >= b.timestamp_s)
        return b;
    if (time_s <= a.timestamp_s)
        return a;
    const double t = (time_s - a.timestamp_s) / (b.timestamp_s - a.timestamp_s);
    auto angle = [t](double x, double y) {
        x = std::remainder(x, 2 * pi);
        return std::remainder(x + t * std::remainder(std::remainder(y, 2 * pi) - x, 2 * pi),
                              2 * pi);
    };
    Entity e = a;
    e.timestamp_s = time_s;
    e.position = {angle(a.position.longitude_rad, b.position.longitude_rad),
                  std::lerp(a.position.latitude_rad, b.position.latitude_rad, t)};
    if (a.heading_rad && b.heading_rad)
        e.heading_rad = angle(*a.heading_rad, *b.heading_rad);
    if (a.roll_rad && b.roll_rad)
        e.roll_rad = angle(*a.roll_rad, *b.roll_rad);
    if (a.pitch_rad && b.pitch_rad)
        e.pitch_rad = std::lerp(*a.pitch_rad, *b.pitch_rad, t);
    if (a.altitude && b.altitude && a.altitude->reference == b.altitude->reference)
        e.altitude->altitude_m = std::lerp(a.altitude->altitude_m, b.altitude->altitude_m, t);
    return e;
}
void Entities::register_icon(std::string key, EntityIcon image) {
    if (key.empty() || icons_.contains(key) || !image.width_px || !image.height_px ||
        image.width_px > 512 || image.height_px > 512 ||
        image.rgba.size() != 4 * image.width_px * image.height_px)
        throw std::invalid_argument("Invalid entity icon");
    for (std::size_t i = 0; i < image.rgba.size(); i += 4)
        for (unsigned c = 0; c < 3; ++c)
            if (image.rgba[i + c] > image.rgba[i + 3])
                throw std::invalid_argument("Expected premultiplied pixels");
    icons_.emplace(std::move(key), std::make_shared<const EntityIcon>(std::move(image)));
}
std::shared_ptr<const EntityIcon> Entities::icon(const std::string& key) const {
    return key.empty() ? nullptr : icons_.at(key);
}
void Entities::update(std::span<const Entity> reports) {
    std::unordered_set<std::string_view> seen;
    seen.reserve(reports.size());
    for (const auto& e : reports) {
        validate(e);
        const auto found = tracks_.find(e.id);
        if (!seen.insert(e.id).second || (!e.icon.empty() && !icons_.contains(e.icon)) ||
            (found != tracks_.end() && found->second.latest.timestamp_s > e.timestamp_s))
            throw std::invalid_argument("Duplicate, unknown icon or stale entity");
    }
    for (const auto& e : reports) {
        auto [it, fresh] = tracks_.try_emplace(e.id);
        auto& track = it->second;
        const bool advance = fresh || e.timestamp_s > track.latest.timestamp_s;
        auto& h = track.history;
        if (track.automatic && !h.empty())
            h.back() = track.latest.position;
        if (!fresh && advance)
            track.previous = std::move(track.latest);
        track.display = track.latest = e;
        if (track.automatic && !e.history_limit)
            h.clear();
        track.automatic = e.history_limit != 0;
        if (!track.automatic)
            continue;
        if (advance || h.empty())
            h.push_back(e.position);
        else
            h.back() = e.position;
        if (h.size() > e.history_limit)
            h.erase(h.begin(), h.end() - e.history_limit);
    }
}
void Entities::set_history(const std::string& id, std::span<const GeographicPoint> path,
                           std::size_t limit) {
    if (!std::all_of(path.begin(), path.end(), valid_point))
        throw std::invalid_argument("Invalid history");
    const auto tail = path.last(std::min(path.size(), limit));
    auto& track = tracks_.at(id);
    track.history = Polyline(tail.begin(), tail.end());
    track.automatic = false;
}
void Entities::sample(double time_s) {
    if (!std::isfinite(time_s))
        throw std::invalid_argument("Invalid sample time");
    for (auto& [id, t] : tracks_) {
        if (t.previous)
            t.display = interpolate_entity(*t.previous, t.latest, time_s);
        if (t.automatic && !t.history.empty())
            t.history.back() = t.display.position;
    }
}
bool Entities::due(const std::string& id, double time_s) const {
    if (!std::isfinite(time_s))
        throw std::invalid_argument("Invalid report time");
    auto it = tracks_.find(id);
    return it == tracks_.end() ||
           time_s >= it->second.latest.timestamp_s + 1 / it->second.latest.update_hz;
}
void Entities::show(const std::string& id, bool on) {
    auto& t = tracks_.at(id);
    t.latest.visible = t.display.visible = on;
    if (t.previous)
        t.previous->visible = on;
}
} // namespace earthforge
