#pragma once

#include "vibra/histh_measurement.hpp"

#include <chrono>
#include <string>
#include <string_view>

namespace vibra::portable {

struct HisthWallClock {
    std::string compact_utc;  // YYYYMMDDHHMMSS for XML sDATE/eDATE
    std::string iso_utc;      // YYYY-MM-DDTHH:MM:SSZ for provenance
};

// Converts a system-clock instant to UTC with one-second precision, matching
// the observed native XML date spelling.
bool format_histh_wallclock(std::chrono::system_clock::time_point instant,
                            HisthWallClock& output) noexcept;

// Serializes an already measured snapshot into the native-shaped XML and a
// separate measurement provenance JSON. The XML writer alone computes the
// published six-decimal statistics. No measurement is performed here.
bool render_histh_artifacts(const HisthMeasurementSnapshot& snapshot,
                            std::string_view version,
                            const HisthWallClock& started,
                            const HisthWallClock& finished,
                            std::string& xml_output,
                            std::string& metadata_json_output);

// Renders both strings first, then publishes both through temporary files.
// Missing/invalid measurement leaves existing destinations untouched and
// returns false with a diagnostic in error. This is the driver-side publication
// boundary used after the real frame stream has ended.
bool write_histh_artifacts(const HisthMeasurementSnapshot& snapshot,
                           std::string_view version,
                           const HisthWallClock& started,
                           const HisthWallClock& finished,
                           const std::string& xml_path,
                           const std::string& metadata_json_path,
                           std::string& error);

}  // namespace vibra::portable
