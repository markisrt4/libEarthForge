// ORC map_command_server.cpp and map_event_publisher.cpp, docs/OpenRoadCode-LICENSE.
#include "earthforge/transport/orc_presentation.hpp"
#include <cmath>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>

namespace earthforge {
namespace {
using Json = nlohmann::json;
constexpr double radians = std::numbers::pi / 180;
double number(const Json& value) {
    if (!value.is_number())
        throw std::invalid_argument("Expected number");
    return value.get<double>();
}
} // namespace
bool OrcPresentation::command(std::string_view payload, CameraIf& camera, double now_s) {
    if (!std::isfinite(now_s))
        return false;
    try {
        const auto data = Json::parse(payload.begin(), payload.end());
        const auto name = data.at("command").get<std::string>();
        const auto point = [&] {
            return GeographicPoint{number(data.at("longitude")) * radians,
                                   number(data.at("latitude")) * radians};
        };
        if (name == "set_follow") {
            follow_.set_enabled(data.at("enabled").get<bool>());
            return true;
        }
        if (name == "set_position") {
            const auto optional = [&](const char* key, double scale) -> std::optional<double> {
                if (!data.contains(key) || data.at(key).is_null())
                    return {};
                return number(data.at(key)) * scale;
            };
            motion_.update({point(), optional("heading", radians)}, optional("course", radians),
                           optional("speed_m_s", 1), data.value("smooth", false), now_s);
            return true;
        }
        auto pose = camera.view();
        bool follow = false;
        if (name == "set_camera") {
            pose = {point(), number(data.at("zoom")), number(data.at("bearing")) * radians,
                    number(data.at("pitch")) * radians};
            follow = data.value("follow_position", false);
        } else if (name == "set_center")
            pose.center = point();
        else if (name == "set_zoom")
            pose.zoom_level = number(data.at("zoom"));
        else if (name == "set_pitch")
            pose.pitch_rad = number(data.at("pitch")) * radians;
        else if (name == "set_bearing")
            pose.bearing_rad = number(data.at("bearing")) * radians;
        else
            return false;
        if (!camera.set_view(pose))
            return false;
        if (name == "set_camera" || name == "set_center")
            follow_.camera_update(follow);
        ready_ = true;
        return true;
    } catch (const Json::exception&) {
        return false;
    } catch (const std::invalid_argument&) {
        return false;
    }
}

std::optional<VehicleFrame> OrcPresentation::advance(CameraIf& camera, double now_s) {
    auto frame = motion_.sample(now_s);
    if (frame && follow_.enabled() && !follow_.apply(camera, *frame))
        throw std::runtime_error("Follow camera rejected vehicle position");
    return frame;
}

std::optional<std::string> OrcPresentation::feedback(const CameraIf& camera, double now_s) {
    if (!ready_ || !std::isfinite(now_s) || (last_ && now_s < last_s_ + 0.05))
        return {};
    const auto pose = camera.view();
    if (last_ == pose)
        return {};
    auto payload = Json{{"latitude", pose.center.latitude_rad / radians},
                        {"longitude", pose.center.longitude_rad / radians},
                        {"zoom", pose.zoom_level},
                        {"bearing", pose.bearing_rad / radians},
                        {"pitch", pose.pitch_rad / radians}}
                       .dump();
    last_ = pose;
    last_s_ = now_s;
    return payload;
}
} // namespace earthforge
