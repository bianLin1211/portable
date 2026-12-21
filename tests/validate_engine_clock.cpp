#include "vibra/engine_clock.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::uint64_t double_bits(double value) {
    static_assert(sizeof(value) == sizeof(std::uint64_t), "expected binary64");
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(value));
    return bits;
}

double bits_double(std::uint64_t bits) {
    double value = 0.0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

double hex_double(const std::string& text) {
    return bits_double(std::stoull(text, nullptr, 16));
}

struct Expected {
    double frequency = 0.0;
    double baseline = 0.0;
    double measured = 0.0;
    double offset = 0.0;
    double previous = 0.0;
    double elapsed = 0.0;
};

bool state_equal(const vibra::portable::EngineFrameClock& c, const Expected& e) {
    return double_bits(c.counter_frequency) == double_bits(e.frequency) &&
           double_bits(c.baseline_counter_seconds) == double_bits(e.baseline) &&
           double_bits(c.measured_counter_seconds) == double_bits(e.measured) &&
           double_bits(c.offset_seconds) == double_bits(e.offset) &&
           double_bits(c.previous_timestamp) == double_bits(e.previous) &&
           double_bits(c.elapsed_seconds) == double_bits(e.elapsed);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    if (!input) return 3;
    std::string line;
    if (!std::getline(input, line) || line != "# VIBRA_NATIVE_ENGINE_CLOCK_V1") return 4;
    if (!std::getline(input, line)) return 5;
    vibra::portable::EngineFrameClock clock;
    int initial = 0;
    int updates = 0;
    int offset_resets = 0;
    int rewind_resets = 0;
    int zero_offset_resets = 0;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        std::istringstream row(line);
        std::vector<std::string> cell;
        for (std::string value; std::getline(row, value, '\t');) cell.push_back(value);
        if (cell.size() != 10) return 6;
        Expected e{hex_double(cell[4]), hex_double(cell[5]), hex_double(cell[6]),
                   hex_double(cell[7]), hex_double(cell[8]), hex_double(cell[9])};
        if (cell[0] == "initial") {
            vibra::portable::initialize_engine_frame_clock(clock, e.frequency, e.baseline);
            if (!state_equal(clock, e) || cell[3] != "0000000000000000") return 7;
            ++initial;
        } else if (cell[0] == "update") {
            const std::int64_t ticks = std::stoll(cell[2]);
            const double stamp = hex_double(cell[3]);
            const double prior_offset = clock.offset_seconds;
            const double actual = vibra::portable::advance_engine_frame_clock(clock, ticks, stamp);
            if (double_bits(actual) != double_bits(e.elapsed) || !state_equal(clock, e)) {
                std::cerr << "clock mismatch at update " << updates << " (" << cell[1] << ")\n";
                return 8;
            }
            if (double_bits(e.offset) != double_bits(prior_offset)) {
                ++offset_resets;
                // The first initialization is the zero-offset rule, not rewind.
                if (prior_offset == 0.0) ++zero_offset_resets;
                else ++rewind_resets;
            }
            ++updates;
        } else {
            return 9;
        }
    }
    if (initial != 1 || updates != 67) return 10;

    // Synthetic controls for branches not all represented by fresh records.
    vibra::portable::EngineFrameClock c;
    vibra::portable::initialize_engine_frame_clock(c, 100.0, 10.0);
    double out = vibra::portable::advance_engine_frame_clock(c, 1500, 0.0);
    if (out != 5.0 || c.measured_counter_seconds != 5.0 || c.offset_seconds != 5.0 ||
        c.previous_timestamp != 0.0) return 11;
    out = vibra::portable::advance_engine_frame_clock(c, 1600, 0.25);
    if (out != 5.25 || c.measured_counter_seconds != 6.0 || c.offset_seconds != 5.0 ||
        c.previous_timestamp != 0.25) return 12;
    out = vibra::portable::advance_engine_frame_clock(c, 1700, 0.25);
    if (out != 5.25 || c.measured_counter_seconds != 7.0 || c.offset_seconds != 5.0) return 13;
    out = vibra::portable::advance_engine_frame_clock(c, 1800, 0.125);
    if (out != 8.125 || c.measured_counter_seconds != 8.0 || c.offset_seconds != 8.0 ||
        c.previous_timestamp != 0.125) return 14;
    out = vibra::portable::advance_engine_frame_clock(c, 1900, 0.5);
    if (out != 8.5 || c.measured_counter_seconds != 9.0 || c.offset_seconds != 8.0) return 15;
    c.offset_seconds = std::numeric_limits<double>::quiet_NaN();
    out = vibra::portable::advance_engine_frame_clock(c, 2000, 1.0);
    if (!std::isnan(c.offset_seconds) || !std::isnan(out) || c.measured_counter_seconds != 10.0)
        return 16;

    std::cout << "PASS native_engine_clock updates=" << updates
              << " bit_exact_states=" << updates * 6
              << " offset_resets=" << offset_resets
              << " rewind_resets=" << rewind_resets
              << " zero_offset_resets=" << zero_offset_resets
              << " rewind_and_offset_controls=true\n";
    return 0;
}
