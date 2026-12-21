#include "vibra/period_stats.hpp"

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace vibra::portable;

namespace {
std::uint32_t bits(float value) {
    std::uint32_t raw = 0;
    std::memcpy(&raw, &value, sizeof(raw));
    return raw;
}

std::uint64_t bits(double value) {
    std::uint64_t raw = 0;
    std::memcpy(&raw, &value, sizeof(raw));
    return raw;
}

float from_bits(std::uint32_t raw) {
    float value = 0.0f;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
}

double double_from_bits(std::uint64_t raw) {
    double value = 0.0;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
}

template <typename Integer>
Integer hex_integer(const std::string& text) {
    std::istringstream value(text);
    Integer result = 0;
    value >> std::hex >> result;
    return result;
}

std::uint32_t hex32(const std::string& text) {
    return hex_integer<std::uint32_t>(text);
}

std::uint64_t hex64(const std::string& text) {
    return hex_integer<std::uint64_t>(text);
}

bool equal_bits(float actual, std::uint32_t expected, const char* what) {
    if (bits(actual) == expected) return true;
    std::cerr << "FAIL " << what << " expected=" << std::hex << expected
              << " actual=" << bits(actual) << std::dec << " (" << actual << ")\n";
    return false;
}

bool equal_bits(double actual, std::uint64_t expected, const char* what) {
    if (bits(actual) == expected) return true;
    std::cerr << "FAIL " << what << " expected=" << std::hex << expected
              << " actual=" << bits(actual) << std::dec << " (" << actual << ")\n";
    return false;
}

std::vector<std::string> columns(const std::string& line) {
    std::vector<std::string> cells;
    std::istringstream row(line);
    std::string cell;
    while (std::getline(row, cell, '\t')) cells.push_back(cell);
    return cells;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_period_stats native_period_vectors.tsv\n";
        return 2;
    }
    std::ifstream input(argv[1]);
    if (!input) {
        std::cerr << "cannot read fixture\n";
        return 2;
    }
    std::vector<std::string> coeffs;
    std::vector<std::vector<std::string>> calls;
    std::vector<std::string> ring1;
    std::vector<std::string> ring2;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto cells = columns(line);
        if (cells[0] == "coeffs") coeffs = std::move(cells);
        else if (cells[0] == "ring1") ring1 = std::move(cells);
        else if (cells[0] == "ring2") ring2 = std::move(cells);
        else if (cells[0] == "calls") {
            if (cells.size() != 2 || cells[1] != "50") {
                std::cerr << "unexpected call count\n";
                return 2;
            }
        } else if (cells[0] == "call") {
            continue;
        } else if (!cells[0].empty() &&
                   cells[0].find_first_not_of("0123456789") == std::string::npos) {
            calls.push_back(std::move(cells));
        } else {
            std::cerr << "unexpected fixture row " << cells[0] << "\n";
            return 2;
        }
    }
    if (coeffs.size() != 6 || ring1.size() != 101 || ring2.size() != 101 || calls.size() != 50) {
        std::cerr << "unexpected fixture dimensions\n";
        return 2;
    }
    PeriodBiquadTaps taps{};
    taps.a0 = from_bits(hex32(coeffs[1]));
    taps.a1 = from_bits(hex32(coeffs[2]));
    taps.a2 = from_bits(hex32(coeffs[3]));
    taps.b1 = from_bits(hex32(coeffs[4]));
    taps.b2 = from_bits(hex32(coeffs[5]));

    bool ok = true;
    std::size_t publications = 0;
    std::size_t exact_scalars = 0;
    PeriodTrackerState tracker{};
    PeriodPublication reported{};
    // Replay the captured stream from a clean filter. Call zero materializes
    // the native coefficients lazily. Between zero and one the native journal
    // shows a statistics-only reset that retains the filter history.
    reset_period_tracker(tracker, double_from_bits(hex64(calls[0][1])));
    for (std::size_t i = 0; i < calls.size(); ++i) {
        const auto& row = calls[i];
        if (row.size() != 19 || std::stoul(row[0]) != i) {
            std::cerr << "unexpected call row width/index\n";
            return 2;
        }
        const double time = double_from_bits(hex64(row[1]));
        if (i == 1) {
            // Any seed <= the next engine time gives the same first-call
            // reset; use that next engine time as the visible new origin.
            reset_period_statistics(tracker, time);
        }
        const auto publication = update_period_tracker(
            tracker, taps, from_bits(hex32(row[2])), time);
        const bool expect_published = row[18] == "1";
        if (publication.has_value() != expect_published) {
            std::cerr << "FAIL publication call=" << i << "\n";
            ok = false;
        }
        if (publication) {
            ++publications;
            reported = *publication;
        }
        const auto check = [&](float actual, std::size_t col, const char* name) {
            ok &= equal_bits(actual, hex32(row[col]), name);
            ++exact_scalars;
        };
        check(tracker.filter.x1, 3, "filter_x1");
        check(tracker.filter.x2, 4, "filter_x2");
        check(tracker.filter.y1, 5, "filter_y1");
        check(tracker.filter.y2, 6, "filter_y2");
        check(tracker.last_filtered, 7, "last_filtered");
        ok &= equal_bits(tracker.previous_zero_time, hex64(row[8]), "previous_zero_time");
        ok &= equal_bits(tracker.previous_sample_time, hex64(row[9]), "previous_sample_time");
        ++exact_scalars;
        ++exact_scalars;
        if (tracker.bank.next_index() != std::stoul(row[10]) ||
            tracker.bank.total_writes() != std::stoul(row[11]) ||
            tracker.bank.valid_count() != std::stoul(row[12])) {
            std::cerr << "FAIL window counters call=" << i << "\n";
            ok = false;
        }
        check(tracker.bank.shared_sum(), 13, "shared_sum");
        check(reported.f6, 14, "reported_F6");
        check(reported.f7, 15, "reported_F7");
        check(reported.f8, 16, "reported_F8");
        check(reported.f9, 17, "reported_F9");
    }
    if (publications != 8) {
        std::cerr << "FAIL publication count\n";
        ok = false;
    }
    for (std::size_t i = 0; i < 100; ++i) {
        ok &= equal_bits(tracker.bank.first_values()[i], hex32(ring1[i + 1]), "final_ring1");
        ok &= equal_bits(tracker.bank.second_values()[i], hex32(ring2[i + 1]), "final_ring2");
    }

    // Shared accumulator insertion/removal contract in a small deterministic
    // case, including the second insertion's ignored return value.
    PeriodStatBank100 bank;
    float first_return = bank.insert_first(1.0f);
    float second_return = bank.insert_second(first_return);
    first_return = bank.insert_first(3.0f);
    second_return = bank.insert_second(first_return);
    const float ignored = bank.insert_first(FLT_MAX);
    (void)second_return;
    (void)ignored;
    ok &= equal_bits(bank.shared_sum(), bits(20.0f / 3.0f), "shared_sum_after_insert");
    if (bank.valid_count() != 4 || bank.next_index() != 5 || bank.total_writes() != 5) {
        std::cerr << "FAIL shared cursor after inserts\n";
        ok = false;
    }

    // Identity filter with two accepted crossings. The native interpolation
    // anchors on the preceding sample time, so the first crossing is at 1.5
    // and the second at 3.5; the accepted periods are 1.5 and 2.0.
    PeriodTrackerState tracker_small{};
    reset_period_tracker(tracker_small, 0.0);
    PeriodBiquadTaps identity{};
    identity.a0 = 1.0f;
    if (update_period_tracker(tracker_small, identity, -1.0f, 1.0)) {
        std::cerr << "FAIL published on negative sample\n";
        ok = false;
    }
    const auto p2 = update_period_tracker(tracker_small, identity, 1.0f, 2.0);
    if (!p2) {
        std::cerr << "FAIL missing first crossing\n";
        ok = false;
    } else {
        ok &= equal_bits(p2->f6, bits(1.5f), "tracker_F6");
        ok &= equal_bits(p2->f7, bits(0.0f), "tracker_F7");
        ok &= equal_bits(p2->f8, bits(1.5f), "tracker_F8");
        ok &= equal_bits(p2->f9, bits(0.0f), "tracker_F9");
    }
    ok &= equal_bits(tracker_small.previous_zero_time, bits(1.5), "first_crossing_time");
    if (update_period_tracker(tracker_small, identity, -1.0f, 3.0)) {
        std::cerr << "FAIL published on descending sample\n";
        ok = false;
    }
    const auto p3 = update_period_tracker(tracker_small, identity, 1.0f, 4.0);
    if (!p3) {
        std::cerr << "FAIL missing second crossing\n";
        ok = false;
    } else {
        ok &= equal_bits(p3->f8, bits(2.0f), "tracker_second_period");
        // F6 is the shared accumulator return, not an average of ring one
        // alone. Before its insertion the pool holds (1.5, 1.5); afterwards
        // (1.5, 2.0, 1.5), hence 5/3. The second ring insertion is ignored.
        ok &= equal_bits(p3->f6, bits(1.66666663f), "tracker_second_F6");
        ok &= equal_bits(p3->f7, bits(0.25f), "tracker_second_F7");
        // Native single-precision mean/variance rounding gives this exact
        // bit pattern for ten times the second ring's population deviation.
        ok &= equal_bits(p3->f9, hex32("3f555552"), "tracker_second_F9");
    }
    ok &= equal_bits(tracker_small.previous_zero_time, bits(3.5), "second_crossing_time");

    // Statistics-only reset must preserve the biquad history but clear both
    // rings, using cursor, last value and both time anchors.
    const PeriodBiquadState saved_filter = tracker_small.filter;
    reset_period_statistics(tracker_small, 10.0);
    ok &= equal_bits(tracker_small.filter.x1, bits(saved_filter.x1), "reset_keeps_x1");
    ok &= equal_bits(tracker_small.filter.y1, bits(saved_filter.y1), "reset_keeps_y1");
    ok &= equal_bits(tracker_small.last_filtered, bits(0.0f), "reset_clears_last");
    ok &= equal_bits(tracker_small.previous_zero_time, bits(10.0), "reset_seeds_zero");
    ok &= equal_bits(tracker_small.previous_sample_time, bits(0.0), "reset_clears_sample");
    if (tracker_small.bank.next_index() || tracker_small.bank.total_writes() ||
        tracker_small.bank.valid_count() || tracker_small.bank.shared_sum() != 0.0f) {
        std::cerr << "FAIL statistics-only reset\n";
        ok = false;
    }

    // Direct R08.5 contract checks for the two public primitives that were
    // previously exercised only through higher-level period operations.
    // Null/zero-count moments are successful empty queries; FLT_MAX entries
    // are excluded from the population deviation. The chosen finite values
    // are exact in binary32, so both the result fields and cursor updates can
    // be compared without tolerances.
    const float window_value = 7.0f;
    const PeriodWindowMoments no_values = period_window_moments(nullptr, 4);
    const PeriodWindowMoments no_count = period_window_moments(&window_value, 0);
    const PeriodWindowMoments single = period_window_moments(&window_value, 1);
    if (no_values.valid != 0 || no_values.mean != 0.0f || no_values.stddev != 0.0f ||
        no_count.valid != 0 || no_count.mean != 0.0f || no_count.stddev != 0.0f ||
        single.valid != 1 || single.mean != 7.0f || single.stddev != 0.0f) {
        std::cerr << "FAIL window empty-and-single contract\n";
        ok = false;
    }
    const float window[] = {FLT_MAX, 1.0f, FLT_MAX, 3.0f};
    const PeriodWindowMoments moments = period_window_moments(window, 4);
    if (moments.valid != 2 || moments.mean != 2.0f || moments.stddev != 1.0f) {
        std::cerr << "FAIL window sentinel-and-population contract\n";
        ok = false;
    }

    // Zero history with unit a0 is the exact one-sample pass-through case.
    // Verify that the returned output and the four caller-owned history fields
    // are updated, while the const taps and the caller's future input remain
    // independent values.
    PeriodBiquadTaps direct_taps{};
    direct_taps.a0 = 1.0f;
    PeriodBiquadState direct_state{};
    const float first = period_biquad_step(3.0f, direct_taps, direct_state);
    const float second = period_biquad_step(-2.0f, direct_taps, direct_state);
    if (bits(first) != bits(3.0f) || bits(second) != bits(-2.0f) ||
        bits(direct_state.x1) != bits(-2.0f) || bits(direct_state.x2) != bits(3.0f) ||
        bits(direct_state.y1) != bits(-2.0f) || bits(direct_state.y2) != bits(3.0f) ||
        bits(direct_taps.a0) != bits(1.0f)) {
        std::cerr << "FAIL direct biquad output-and-state contract\n";
        ok = false;
    }

    if (!ok) return 1;
    std::cout << "PASS native_procdt_stream calls=50 exact_float_and_time_fields=" << exact_scalars
              << " publications=8 final_rings=2x100 exact_ring_entries=200"
              << " shared_bank_and_reset_contracts=true"
              << " direct_biquad_and_window_contracts=true\n";
    return 0;
}
