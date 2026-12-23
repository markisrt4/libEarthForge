#include "scenario.hpp"
#include <sstream>
#include <stdexcept>

namespace earthforge {
std::vector<RecordedFrame> read_scenario(std::istream& input) {
    std::vector<RecordedFrame> frames;
    Overlays validator;
    std::string line;
    for (unsigned number = 1; std::getline(input, line); ++number) {
        if (line.empty() || line.front() == '#')
            continue;
        std::istringstream row(line);
        RecordedFrame frame{};
        auto& v = frame.vehicle;
        auto& p = frame.plane;
        p.icao = "ABC123";
        p.callsign = "EF1";
        double heading, altitude, yaw, pitch, roll;
        std::string extra;
        try {
            if (!(row >> v.position.longitude_rad >> v.position.latitude_rad >> heading >>
                  p.position.longitude_rad >> p.position.latitude_rad >> altitude >> yaw >> pitch >>
                  roll) ||
                row >> extra)
                throw std::invalid_argument("expected nine SI values");
            v.heading_rad = heading;
            p.altitude = AircraftAltitude{altitude, AltitudeReference::ellipsoid};
            p.heading_rad = yaw;
            p.course_rad = yaw;
            p.pitch_rad = pitch;
            p.roll_rad = roll;
            validator.update_vehicle(v);
            validator.update_aircraft({p});
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument("Scenario line " + std::to_string(number) + ": " +
                                        error.what());
        }
        frames.push_back(std::move(frame));
    }
    if (frames.empty() || !input.eof())
        throw std::invalid_argument("Empty or unreadable scenario");
    return frames;
}
} // namespace earthforge
