#include "vibra/derived.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool read_double(std::istringstream& row, double& value) {
    std::string cell;
    if (!std::getline(row, cell, '\t')) return false;
    try {
        std::size_t used = 0;
        value = std::stod(cell, &used);
        return used == cell.size() && std::isfinite(value);
    } catch (...) {
        return false;
    }
}

bool close(double actual, double expected, double tolerance) {
    return std::isfinite(actual) && std::fabs(actual - expected) <= tolerance;
}

}  // namespace

int main(int argc, char** argv) {
    namespace d = vibra::portable::derived;
    std::size_t fh_rows = 0, fh_matches = 0, fh_curves = 0;
    std::size_t ie_comment_rows = 0, ie_comment_matches = 0;
    std::size_t ie_curve_frames = 0, ie_curve_matches = 0;
    std::size_t ie_curve_coordinates = 0;
    std::size_t ie_correlation_frames = 0, ie_correlation_matches = 0;
    std::size_t ie_correlation_coordinates = 0;
    std::size_t brain_series_rows = 0, brain_series_matches = 0;
    std::size_t brain_series_fields = 0;
    std::size_t brain_level_display_rows = 0, brain_level_display_matches = 0;
    std::size_t ie_summary_display_rows = 0, ie_summary_display_matches = 0;
    std::size_t ie_summary_display_fields = 0;
    std::size_t concentration_display_rows = 0, concentration_display_matches = 0;
    std::size_t concentration_display_fields = 0;
    std::size_t ie_correlation_average_display_rows = 0;
    std::size_t ie_correlation_average_display_matches = 0;
    std::size_t ie_correlation_average_display_fields = 0;
    std::size_t ie_comment_display_rows = 0;
    std::size_t ie_comment_display_matches = 0;
    if (argc < 2 || argc > 27) {
        std::cerr << "usage: validate_derived <native_derived_vectors.tsv> "
                     "[native_vitality_history.tsv] [native_emotional_variation_history.tsv] "
                     "[native_concentration_values.tsv] [native_psych_factor_values.tsv] "
                     "[native_pleasure_history.tsv] "
                     "[native_mind_distribution_excess.tsv] "
                     "[native_mind_distribution_anchor_arrays.tsv] "
                     "[native_mind_distribution_base_curve.tsv] "
                     "[native_view_result_derived.tsv] "
                     "[native_brain_fatigue_state.tsv] "
                     "[native_mind_distribution_fh_vectors.tsv] "
                     "[native_examination_result_class.tsv] "
                     "[native_energy_curve_points.tsv] "
                     "[native_brain_fatigue_reference_curves.tsv] "
                     "[native_vitality_concentration_reference_curves.tsv] "
                     "[native_emotional_variation_source_boundaries.tsv] "
                     "[native_ie_change_comment.tsv] "
                     "[native_ie_change_curve_frames.tsv] "
                     "[native_brain_fatigue_series_display.tsv] "
                     "[native_brain_fatigue_level_display.tsv] "
                     "[native_ie_correlation_curve_frames.tsv] "
                     "[native_ie_change_summary_display.tsv] "
                     "[native_concentration_display.tsv] "
                     "[native_ie_correlation_average_display.tsv] "
                     "[native_ie_change_comment_display.tsv]\n";
        return 64;
    }
    std::ifstream input(argv[1]);
    if (!input) {
        std::cerr << "cannot open vectors: " << argv[1] << "\n";
        return 66;
    }
    std::string line;
    if (!std::getline(input, line)) return 65;

    std::size_t rows = 0;
    std::size_t checks = 0;
    double worst_pleasure = 0.0;
    double worst_level = 0.0;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        std::istringstream row(line);
        std::string sample;
        double n = 0.0;
        if (!std::getline(row, sample, '\t') || !read_double(row, n) ||
            n != 148.0) {
            std::cerr << "bad vector header\n";
            return 65;
        }
        std::vector<double> i1(148), e1(148);
        double fatigue[10];
        double pleasure[8];
        double p27 = 0.0;
        for (double& value : i1) if (!read_double(row, value)) return 65;
        for (double& value : e1) if (!read_double(row, value)) return 65;
        for (double& value : fatigue) if (!read_double(row, value)) return 65;
        for (double& value : pleasure) if (!read_double(row, value)) return 65;
        if (!read_double(row, p27)) return 65;
        double expected_info = 0.0, expected_energy = 0.0, expected_level = 0.0;
        double expected_pleasure = 0.0, expected_stability = 0.0;
        double expected_energy_min = 0.0, expected_energy_max = 0.0;
        double expected_info_min = 0.0, expected_info_max = 0.0;
        double expected_correlation = 0.0;
        double expected_fh_info_m = 0.0, expected_vitality = 0.0;
        if (!read_double(row, expected_info) || !read_double(row, expected_energy) ||
            !read_double(row, expected_level) || !read_double(row, expected_pleasure) ||
            !read_double(row, expected_stability) ||
            !read_double(row, expected_energy_min) || !read_double(row, expected_energy_max) ||
            !read_double(row, expected_info_min) || !read_double(row, expected_info_max) ||
            !read_double(row, expected_correlation) ||
            !read_double(row, expected_fh_info_m) ||
            !read_double(row, expected_vitality)) {
            return 65;
        }

        const auto ie = d::information_energy(i1.data(), e1.data(), i1.size());
        if (!close(d::round_to(ie.information, 1), expected_info, 1e-9) ||
            !close(d::round_to(ie.energy, 1), expected_energy, 1e-9)) {
            std::cerr << "FAIL " << sample << " information/energy\n";
            return 1;
        }
        const auto change = d::ie_change_summary(i1.data(), e1.data(), i1.size());
        if (change.information.mean != ie.information || change.energy.mean != ie.energy ||
            !close(d::round_to(change.energy.minimum, 1), expected_energy_min, 1e-9) ||
            !close(d::round_to(change.energy.maximum, 1), expected_energy_max, 1e-9) ||
            !close(d::round_to(change.information.minimum, 1), expected_info_min, 1e-9) ||
            !close(d::round_to(change.information.maximum, 1), expected_info_max, 1e-9) ||
            !close(d::round_to(d::mean_ie_correlation(i1.data(), e1.data(), i1.size()), 2),
                   expected_correlation, 1e-9)) {
            std::cerr << "FAIL " << sample << " native I/E range or correlation report\n";
            return 1;
        }
        const d::FatigueFactors ff{
            fatigue[0], fatigue[1], fatigue[2], fatigue[3], fatigue[4],
            fatigue[5], fatigue[6], fatigue[7], fatigue[8], fatigue[9]};
        const double level = d::brain_fatigue_level(ff);
        const double level_error = std::fabs(d::round_to(level, 2) - expected_level);
        worst_level = std::max(worst_level, level_error);
        if (!close(d::round_to(level, 2), expected_level, 1e-9)) {
            std::cerr << "FAIL " << sample << " fatigue level\n";
            return 1;
        }
        const d::PleasureFactors pf{
            pleasure[0], pleasure[1], pleasure[2], pleasure[3],
            pleasure[4], pleasure[5], pleasure[6], pleasure[7]};
        const double pleasure_value = d::pleasure(pf);
        const double pleasure_error = std::fabs(pleasure_value - expected_pleasure);
        worst_pleasure = std::max(worst_pleasure, pleasure_error);
        // Four-decimal model centres account for up to 3e-4 in the
        // six-decimal vendor report value (see docs/verification log).
        if (!close(pleasure_value, expected_pleasure, 3e-4)) {
            std::cerr << "FAIL " << sample << " pleasure\n";
            return 1;
        }
        if (!close(d::stability(p27), expected_stability, 1e-4)) {
            std::cerr << "FAIL " << sample << " stability\n";
            return 1;
        }
        if (d::vitality_display(expected_fh_info_m) != expected_vitality) {
            std::cerr << "FAIL " << sample << " vitality display\n";
            return 1;
        }
        checks += 11;
        ++rows;
    }
    if (rows != 4) {
        std::cerr << "expected 4 vectors, got " << rows << "\n";
        return 1;
    }

    // Boundary and degenerate cases that are not supplied by the report files.
    if (d::mean_information(nullptr, 0) != 0.0 || d::mean_energy(nullptr, 0) != 0.0) return 1;
    const auto empty_change = d::ie_change_summary(nullptr, nullptr, 0);
    if (empty_change.information.minimum != 0.0 || empty_change.information.mean != 0.0 ||
        empty_change.information.maximum != 0.0 || empty_change.energy.minimum != 0.0 ||
        empty_change.energy.mean != 0.0 || empty_change.energy.maximum != 0.0 ||
        d::mean_ie_correlation(nullptr, nullptr, 0) != 0.0) return 1;
    const double one_i[1] = {0.5};
    const double one_e[1] = {0.25};
    const auto one_change = d::ie_change_summary(one_i, one_e, 1);
    if (one_change.information.minimum != 50.0 || one_change.information.mean != 50.0 ||
        one_change.information.maximum != 50.0 || one_change.energy.minimum != 2.5 ||
        one_change.energy.mean != 2.5 || one_change.energy.maximum != 2.5 ||
        d::mean_ie_correlation(one_i, one_e, 1) != 20.0) return 1;
    const double nonround_i[1] = {0.1};
    const double nonround_e[1] = {0.3};
    // Add_FT_Data narrows both operands and the quotient to binary32 before
    // accumulating. This value is deliberately distinct from the old all-double
    // 10/3 path, while remaining close enough for the displayed two decimals.
    if (d::ie_correlation_value(nonround_i[0], nonround_e[0]) !=
            3.3333332538604736 ||
        d::mean_ie_correlation(nonround_i, nonround_e, 1) !=
            3.3333332538604736 ||
        !close(d::mean_ie_correlation(nonround_i, nonround_e, 1), 10.0 / 3.0, 1e-7) ||
        d::mean_ie_correlation(nonround_i, nonround_e, 1) ==
            d::round_to(10.0 / 3.0, 2)) {
        std::cerr << "FAIL binary32 correlation value\n";
        return 1;
    }
    const double rounded_i[2] = {0.465805, 0.396249};
    const double rounded_e[2] = {0.396249, 0.396249};
    if (d::ie_correlation_value(rounded_i[0], rounded_e[0]) !=
            11.75536060333252 ||
        d::mean_ie_correlation(rounded_i, rounded_e, 1) !=
            11.75536060333252 ||
        d::mean_ie_correlation(rounded_i, rounded_e, 2) !=
            10.877679824829102) {
        std::cerr << "FAIL binary32 correlation accumulation\n";
        return 1;
    }
    const double sum_i[3] = {0.307189, 0.449678, 0.508513};
    const double sum_e[3] = {0.396249, 0.465805, 0.46502};
    const auto rounded_info = d::information_energy(sum_i, sum_e, 3);
    const auto rounded_change = d::ie_change_summary(sum_i, sum_e, 3);
    if (rounded_info.information != 42.1793327331543 ||
        rounded_info.energy != 4.423580169677734 ||
        rounded_change.information.mean != rounded_info.information ||
        rounded_change.energy.mean != rounded_info.energy) {
        std::cerr << "FAIL binary32 mean accumulation\n";
        return 1;
    }
    const double cancellation[3] = {16777216.0, 1.0, 1.0};
    if (d::mean_information(cancellation, 3) != 559240576.0) {
        std::cerr << "FAIL binary32 tie-to-even accumulation\n";
        return 1;
    }
    checks += 5;
    if (d::fatigue_state(-5.0) != d::FatigueState::Fatigue ||
        d::fatigue_state(-2.0) != d::FatigueState::Healthy ||
        d::fatigue_state(0.0) != d::FatigueState::Excellent ||
        d::fatigue_state(-5.0001) != d::FatigueState::Attention ||
        d::fatigue_state(-2.0001) != d::FatigueState::Fatigue ||
        d::fatigue_state(-0.0001) != d::FatigueState::Healthy) return 1;
    if (d::round_to(1.25, 1) != 1.3 || d::round_to(-1.25, 1) != -1.3 ||
        d::round_to(1.35, 1) != 1.4) {
        std::cerr << "FAIL decimal rounding ties\n";
        return 1;
    }
    if (d::vitality_display(1.925) != 1.92 || d::vitality_display(1.025) != 1.02 ||
        d::vitality_display(1.615) != 1.62) {
        std::cerr << "FAIL vitality native display ties\n";
        return 1;
    }
    // Native StateOfMind/Pleasure stability strings paired with M/P27.
    struct StabilityDisplayCase { double p27; const char* reported; };
    const StabilityDisplayCase stability_cases[] = {
        {0.643521, "64.352097"}, {0.672886, "67.288597"},
        {0.697457, "69.745697"}, {0.912551, "91.255096"},
        {0.653436, "65.343597"},
    };
    for (const auto& item : stability_cases) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(6) << d::stability_display(item.p27);
        if (text.str() != item.reported) {
            std::cerr << "FAIL stability native display " << item.p27 << "\n";
            return 1;
        }
        checks += 1;
    }
    const double stability_nan = std::numeric_limits<double>::quiet_NaN();
    if (!std::isnan(d::stability_display(stability_nan)) ||
        !std::isinf(d::stability_display(std::numeric_limits<double>::infinity())) ||
        d::stability_display(std::numeric_limits<double>::infinity()) < 0.0) {
        std::cerr << "FAIL stability display non-finite input\n";
        return 1;
    }
    // Native MindDistribution x grids: all nine rates observed in the legacy
    // cohort, checked at the final bin. The final two cases distinguish the
    // binary32 -> six-significant-digit rate rounding from a binary64 or
    // fixed-decimal-places approximation.
    struct DistributionXCase { double fps; const char* reported; };
    const DistributionXCase distribution_x_cases[] = {
        {4.923414, "4.923410"}, {4.920722, "4.920720"},
        {4.880694, "4.880690"}, {4.883342, "4.883340"},
        {4.964148, "4.964150"}, {4.966887, "4.966890"},
        {32.258064, "32.258099"}, {6.4, "6.400000"},
        {4.608295, "4.608290"},
    };
    for (const auto& item : distribution_x_cases) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(6)
             << d::mind_distribution_x_display(255, item.fps);
        if (text.str() != item.reported) {
            std::cerr << "FAIL mind distribution x " << item.fps << "\n";
            return 1;
        }
        checks += 1;
    }
    if (d::mind_distribution_x_display(0, 4.923414) != 0.0 ||
        !std::isnan(d::mind_distribution_x_display(256, 4.923414)) ||
        !std::isnan(d::mind_distribution_x_display(1, 0.0)) ||
        !std::isnan(d::mind_distribution_x_display(1, stability_nan)) ||
        !std::isnan(d::mind_distribution_x_display(1,
                    std::numeric_limits<double>::infinity()))) {
        std::cerr << "FAIL mind distribution x domain\n";
        return 1;
    }
    // Conditional MindDistribution y helper, after the native anchor is known.
    // The low bins are masked before the raw>anchor excess branch.
    struct DistributionYCase {
        std::size_t index; double raw; double anchor; const char* reported;
    };
    const DistributionYCase distribution_y_cases[] = {
        {0, 999.0, 100.0, "0.000000"}, {5, 0.0, 140.0, "0.000000"},
        {6, 140.0, 140.0, "1.000000"}, {7, 70.0, 140.0, "0.500000"},
        {8, 100.0, 1000.0, "0.100000"}, {10, 150.0, 100.0, "0.000001"},
        {11, 199.0, 100.0, "0.000001"}, {12, 200.0, 100.0, "0.000002"},
        {13, 305.0, 100.0, "0.000002"}, {255, 0.0, 1.0, "0.000000"},
    };
    for (const auto& item : distribution_y_cases) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(6)
             << d::mind_distribution_y_display(item.index, item.raw, item.anchor);
        if (text.str() != item.reported) {
            std::cerr << "FAIL mind distribution y boundary\n";
            return 1;
        }
        checks += 1;
    }
    if (!std::isnan(d::mind_distribution_y_display(256, 1.0, 1.0)) ||
        !std::isnan(d::mind_distribution_y_display(10, -1.0, 1.0)) ||
        !std::isnan(d::mind_distribution_y_display(10, 1.0, 0.0)) ||
        !std::isnan(d::mind_distribution_y_display(10, stability_nan, 1.0)) ||
        !std::isnan(d::mind_distribution_y_display(10, 1.0, stability_nan)) ||
        !std::isnan(d::mind_distribution_y_display(10,
                    std::numeric_limits<double>::infinity(), 1.0))) {
        std::cerr << "FAIL mind distribution y domain\n";
        return 1;
    }
    ++checks;
    {
        // Empirical capped-anchor selection; boundary/tie conventions are
        // synthetic interface checks, not native observations.
        std::vector<double> raw(256, 0.0);
        raw[10] = 1'000'000.0;
        raw[12] = 1'500'000.0;
        raw[13] = 2'000'000.0;
        raw[14] = 4'000'000.0;
        raw[20] = 700'000.0;
        if (d::mind_distribution_anchor_index(raw.data(), raw.size()) != 10) {
            std::cerr << "FAIL mind distribution capped anchor\n";
            return 1;
        }
        std::ostringstream one, two, ratio;
        one << std::fixed << std::setprecision(6)
            << d::mind_distribution_y_display_from_raw(raw.data(), raw.size(), 12);
        two << std::fixed << std::setprecision(6)
            << d::mind_distribution_y_display_from_raw(raw.data(), raw.size(), 14);
        ratio << std::fixed << std::setprecision(6)
              << d::mind_distribution_y_display_from_raw(raw.data(), raw.size(), 20);
        if (one.str() != "0.000001" || two.str() != "0.000002" ||
            ratio.str() != "0.700000") {
            std::cerr << "FAIL mind distribution unconditional y\n";
            return 1;
        }
        raw[7] = 1'000'000.0;
        raw[12] = 1'000'001.0;
        if (d::mind_distribution_anchor_index(raw.data(), raw.size()) != 7) {
            std::cerr << "FAIL mind distribution anchor tie convention\n";
            return 1;
        }
        raw[7] = 0.0;
        raw[10] = 1'000'001.0;
        std::fill(raw.begin(), raw.end(), 1'000'001.0);
        if (d::mind_distribution_anchor_index(nullptr, 256) !=
                d::mind_distribution_invalid_anchor ||
            d::mind_distribution_anchor_index(raw.data(), 255) !=
                d::mind_distribution_invalid_anchor ||
            d::mind_distribution_anchor_index(raw.data(), raw.size()) !=
                d::mind_distribution_invalid_anchor ||
            !std::isnan(d::mind_distribution_y_display_from_raw(
                raw.data(), raw.size(), 10)) ||
            !std::isnan(d::mind_distribution_y_display_from_raw(
                raw.data(), raw.size(), 256)) ||
            !std::isnan(d::mind_distribution_y_display_from_raw(
                raw.data(), raw.size(), std::numeric_limits<std::size_t>::max())) ||
            !std::isnan(d::mind_distribution_y_display_from_raw(
                nullptr, 256, 0)) ||
            !std::isnan(d::mind_distribution_y_display_from_raw(
                raw.data(), 255, 256))) {
            std::cerr << "FAIL mind distribution anchor domain\n";
            return 1;
        }
        raw[10] = -1.0;
        std::vector<double> nonfinite(256, 0.0);
        nonfinite[40] = std::numeric_limits<double>::infinity();
        if (d::mind_distribution_anchor_index(raw.data(), raw.size()) !=
                d::mind_distribution_invalid_anchor ||
            d::mind_distribution_anchor_index(nonfinite.data(), nonfinite.size()) !=
                d::mind_distribution_invalid_anchor) {
            std::cerr << "FAIL mind distribution invalid raw array\n";
            return 1;
        }
        ++checks;
    }
    // DrawHuoLiDu compares the stored binary32 against 1f and 2f with strict
    // less-than branches. Near-cut inputs that round to 1f/2f follow the
    // rounded value; an exact raw 2.0 is High, not Normal.
    if (d::vitality_state(0.999999) != d::VitalityState::Low ||
        d::vitality_state(0.99999999) != d::VitalityState::Normal ||
        d::vitality_state(1.0) != d::VitalityState::Normal ||
        d::vitality_state(1.99999994) != d::VitalityState::Normal ||
        d::vitality_state(1.99999999) != d::VitalityState::High ||
        d::vitality_state(2.0) != d::VitalityState::High ||
        d::vitality_state(2.000001) != d::VitalityState::High ||
        d::vitality_state(std::numeric_limits<double>::quiet_NaN()) != d::VitalityState::Unknown ||
        d::vitality_state(std::numeric_limits<double>::infinity()) != d::VitalityState::Unknown) {
        std::cerr << "FAIL vitality state boundaries\n";
        return 1;
    }
    ++checks;

    // DrawJiZhongDu consumes the hidden binary32 score, not its two-decimal
    // serialization. These probes straddle the strict 30f/80f branches while
    // rounding to exactly 30.00 or 80.00 on display.
    if (d::concentration_state_view_result(0.0) != d::ConcentrationState::Low ||
        d::concentration_state_view_result(0.7) != d::ConcentrationState::Normal ||
        d::concentration_state_view_result(0.7000000095367432) != d::ConcentrationState::Low ||
        d::concentration_state_view_result(0.266666717529297) != d::ConcentrationState::High ||
        d::concentration_state_view_result(0.26666671752929705) != d::ConcentrationState::Normal ||
        d::concentration_state_view_result(1.0) != d::ConcentrationState::Low ||
        d::concentration_state_view_result(std::numeric_limits<double>::quiet_NaN()) != d::ConcentrationState::Unknown ||
        d::concentration_state_view_result(std::numeric_limits<double>::infinity()) != d::ConcentrationState::Unknown ||
        d::concentration_state_view_result(-std::numeric_limits<double>::infinity()) != d::ConcentrationState::Unknown) {
        std::cerr << "FAIL view result concentration state boundaries\n";
        return 1;
    }
    ++checks;

    if (d::psych_factor_state(14.9983, 15.0, 25.0) != d::PsychFactorState::Low ||
        d::psych_factor_state(15.0, 15.0, 25.0) != d::PsychFactorState::Normal ||
        d::psych_factor_state(20.0, 15.0, 25.0) != d::PsychFactorState::Normal ||
        d::psych_factor_state(25.0, 15.0, 25.0) != d::PsychFactorState::Normal ||
        d::psych_factor_state(25.0001, 15.0, 25.0) != d::PsychFactorState::High ||
        d::psych_factor_state(20.0, 25.0, 15.0) != d::PsychFactorState::Unknown ||
        d::psych_factor_state(std::numeric_limits<double>::quiet_NaN(), 15.0, 25.0) != d::PsychFactorState::Unknown ||
        d::psych_factor_state(20.0, -std::numeric_limits<double>::infinity(), 25.0) != d::PsychFactorState::Unknown) {
        std::cerr << "FAIL psych factor candidate state boundaries\n";
        return 1;
    }
    ++checks;

    if (d::emotional_variation_display(17.25) != 17.2 ||
        d::emotional_variation_display(15.25) != 15.2 ||
        d::emotional_variation_display(17.75) != 17.8 ||
        d::emotional_variation_display(-17.25) != -17.2 ||
        d::emotional_variation_display(6.05) != 6.1 ||
        d::emotional_variation_display(-6.05) != -6.1 ||
        d::emotional_variation_display(5.95) != 5.9 ||
        !std::isnan(d::emotional_variation_display(std::numeric_limits<double>::quiet_NaN())) ||
        !std::isinf(d::emotional_variation_display(std::numeric_limits<double>::infinity())) ||
        !std::isinf(d::emotional_variation_display(1e100))) {
        std::cerr << "FAIL emotional variation native display ties\n";
        return 1;
    }
    ++checks;

    if (d::emotional_variation_state(-67.6985) != d::EmotionalVariationState::VeryLow ||
        d::emotional_variation_state(-0.0001) != d::EmotionalVariationState::VeryLow ||
        d::emotional_variation_state(0.0) != d::EmotionalVariationState::VeryLow ||
        d::emotional_variation_state(5.999999523162842) != d::EmotionalVariationState::VeryLow ||
        d::emotional_variation_state(5.9999998) != d::EmotionalVariationState::VeryStable ||
        d::emotional_variation_state(6.0) != d::EmotionalVariationState::VeryStable ||
        d::emotional_variation_state(9.999999046325684) != d::EmotionalVariationState::VeryStable ||
        d::emotional_variation_state(9.9999999) != d::EmotionalVariationState::Stable ||
        d::emotional_variation_state(10.0) != d::EmotionalVariationState::Stable ||
        d::emotional_variation_state(19.999998092651367) != d::EmotionalVariationState::Stable ||
        d::emotional_variation_state(19.9999999) != d::EmotionalVariationState::Unstable ||
        d::emotional_variation_state(20.0) != d::EmotionalVariationState::Unstable ||
        d::emotional_variation_state(29.999998092651367) != d::EmotionalVariationState::Unstable ||
        d::emotional_variation_state(29.9999999) != d::EmotionalVariationState::VeryUnstable ||
        d::emotional_variation_state(30.0) != d::EmotionalVariationState::VeryUnstable ||
        d::emotional_variation_state(160.651) != d::EmotionalVariationState::VeryUnstable ||
        d::emotional_variation_state(std::numeric_limits<double>::quiet_NaN()) != d::EmotionalVariationState::Unknown ||
        d::emotional_variation_state(std::numeric_limits<double>::infinity()) != d::EmotionalVariationState::Unknown ||
        d::emotional_variation_state(1e100) != d::EmotionalVariationState::Unknown) {
        std::cerr << "FAIL emotional variation source state boundaries\n";
        return 1;
    }
    ++checks;

    if (d::concentration_state(29.94) != d::ConcentrationState::Low ||
        d::concentration_state(30.00) != d::ConcentrationState::Normal ||
        d::concentration_state(79.81) != d::ConcentrationState::Normal ||
        d::concentration_state(80.00) != d::ConcentrationState::High ||
        d::concentration_state(98.72) != d::ConcentrationState::High ||
        d::concentration_state(std::numeric_limits<double>::quiet_NaN()) != d::ConcentrationState::Unknown ||
        d::concentration_state(std::numeric_limits<double>::infinity()) != d::ConcentrationState::Unknown) {
        std::cerr << "FAIL concentration candidate state boundaries\n";
        return 1;
    }
    ++checks;

    std::size_t history_rows = 0;
    std::size_t history_low = 0, history_normal = 0, history_high = 0;
    if (argc >= 3) {
        std::ifstream history(argv[2]);
        if (!history || !std::getline(history, line) ||
            line != "fh_info_m\tvitality_value\tdecision") {
            std::cerr << "bad vitality history header\n";
            return 65;
        }
        while (std::getline(history, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            double raw = 0.0, shown = 0.0;
            std::string token;
            if (!read_double(row, raw) || !read_double(row, shown) ||
                !std::getline(row, token, '\t') || token.empty()) {
                std::cerr << "bad vitality history row\n";
                return 65;
            }
            const auto actual = d::vitality_state(raw);
            const bool state_ok =
                (actual == d::VitalityState::Low && token == "low") ||
                (actual == d::VitalityState::Normal && token == "normal") ||
                (actual == d::VitalityState::High && token == "high");
            if (!state_ok || d::vitality_display(raw) != shown) {
                std::cerr << "FAIL vitality history row " << history_rows << "\n";
                return 1;
            }
            if (actual == d::VitalityState::Low) ++history_low;
            if (actual == d::VitalityState::Normal) ++history_normal;
            if (actual == d::VitalityState::High) ++history_high;
            ++history_rows;
        }
        if (history_rows != 1896 || history_low != 244 ||
            history_normal != 1346 || history_high != 306) {
            std::cerr << "unexpected vitality history counts\n";
            return 1;
        }
        checks += history_rows * 2;
    }

    std::size_t emotional_rows = 0;
    std::size_t emotional_source_rows = 0, emotional_source_matches = 0;
    std::size_t emotional_very_low = 0, emotional_very_stable = 0;
    std::size_t emotional_stable = 0, emotional_unstable = 0, emotional_very_unstable = 0;
    if (argc >= 4) {
        std::ifstream history(argv[3]);
        if (!history || !std::getline(history, line) ||
            line != "p23_sum_vi\temotional_variation_value\tdecision") {
            std::cerr << "bad emotional variation history header\n";
            return 65;
        }
        while (std::getline(history, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            double raw = 0.0, shown = 0.0;
            std::string token;
            if (!read_double(row, raw) || !read_double(row, shown) ||
                !std::getline(row, token, '\t') || token.empty()) {
                std::cerr << "bad emotional variation history row\n";
                return 65;
            }
            if (d::emotional_variation_display(raw) != shown) {
                std::cerr << "FAIL emotional variation history row " << emotional_rows << "\n";
                return 1;
            }
            const auto actual = d::emotional_variation_state(raw);
            const bool state_ok =
                (actual == d::EmotionalVariationState::VeryLow && token == "very_low") ||
                (actual == d::EmotionalVariationState::VeryStable && token == "very_stable") ||
                (actual == d::EmotionalVariationState::Stable && token == "stable") ||
                (actual == d::EmotionalVariationState::Unstable && token == "unstable") ||
                (actual == d::EmotionalVariationState::VeryUnstable && token == "very_unstable");
            if (!state_ok) {
                std::cerr << "FAIL emotional variation history state row " << emotional_rows << "\n";
                return 1;
            }
            if (token == "very_low") ++emotional_very_low;
            else if (token == "very_stable") ++emotional_very_stable;
            else if (token == "stable") ++emotional_stable;
            else if (token == "unstable") ++emotional_unstable;
            else if (token == "very_unstable") ++emotional_very_unstable;
            else {
                std::cerr << "unknown emotional variation history token\n";
                return 65;
            }
            ++emotional_rows;
        }
        if (emotional_rows != 1896 || emotional_very_low != 1 ||
            emotional_very_stable != 14 || emotional_stable != 1018 ||
            emotional_unstable != 707 || emotional_very_unstable != 156) {
            std::cerr << "unexpected emotional variation history counts\n";
            return 1;
        }
        checks += emotional_rows * 2;
    }

    std::size_t concentration_rows = 0;
    std::size_t concentration_low = 0, concentration_normal = 0, concentration_high = 0;
    if (argc >= 5) {
        std::ifstream history(argv[4]);
        if (!history || !std::getline(history, line) ||
            line != "concentration_value\tdecision") {
            std::cerr << "bad concentration history header\n";
            return 65;
        }
        while (std::getline(history, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            double shown = 0.0;
            std::string token;
            if (!read_double(row, shown) || !std::getline(row, token, '\t') || token.empty()) {
                std::cerr << "bad concentration history row\n";
                return 65;
            }
            const auto actual = d::concentration_state(shown);
            const bool state_ok =
                (actual == d::ConcentrationState::Low && token == "low") ||
                (actual == d::ConcentrationState::Normal && token == "normal") ||
                (actual == d::ConcentrationState::High && token == "high");
            if (!state_ok) {
                std::cerr << "FAIL concentration history row " << concentration_rows << "\n";
                return 1;
            }
            if (actual == d::ConcentrationState::Low) ++concentration_low;
            if (actual == d::ConcentrationState::Normal) ++concentration_normal;
            if (actual == d::ConcentrationState::High) ++concentration_high;
            ++concentration_rows;
        }
        if (concentration_rows != 1896 || concentration_low != 154 ||
            concentration_normal != 1679 || concentration_high != 63) {
            std::cerr << "unexpected concentration history counts\n";
            return 1;
        }
        checks += concentration_rows;
    }

    std::size_t psych_rows = 0;
    std::size_t psych_low = 0, psych_normal = 0, psych_high = 0;
    if (argc >= 6) {
        std::ifstream history(argv[5]);
        if (!history || !std::getline(history, line) ||
            line != "average\trange_min\trange_max\tjudge") {
            std::cerr << "bad psych factor history header\n";
            return 65;
        }
        while (std::getline(history, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            double average = 0.0, lower = 0.0, upper = 0.0;
            std::string token;
            if (!read_double(row, average) || !read_double(row, lower) ||
                !read_double(row, upper) || !std::getline(row, token, '\t') || token.empty()) {
                std::cerr << "bad psych factor history row\n";
                return 65;
            }
            const auto actual = d::psych_factor_state(average, lower, upper);
            const bool state_ok =
                (actual == d::PsychFactorState::Low && token == "low") ||
                (actual == d::PsychFactorState::Normal && token == "normal") ||
                (actual == d::PsychFactorState::High && token == "high");
            if (!state_ok) {
                std::cerr << "FAIL psych factor history row " << psych_rows << "\n";
                return 1;
            }
            if (actual == d::PsychFactorState::Low) ++psych_low;
            if (actual == d::PsychFactorState::Normal) ++psych_normal;
            if (actual == d::PsychFactorState::High) ++psych_high;
            ++psych_rows;
        }
        if (psych_rows != 22752 || psych_low != 2634 ||
            psych_normal != 18746 || psych_high != 1372) {
            std::cerr << "unexpected psych factor history counts\n";
            return 1;
        }
        checks += psych_rows;
    }

    std::size_t pleasure_rows = 0;
    std::size_t pleasure_text_matches = 0;
    std::size_t pleasure_binary32_matches = 0;
    double pleasure_history_worst = 0.0;
    if (argc >= 7) {
        std::ifstream history(argv[6]);
        if (!history || !std::getline(history, line) ||
            line != "p7\tp6\tf5x\tp16\tp17\tp8\tf9\tp26\tnative_pleasure") {
            std::cerr << "bad pleasure history header\n";
            return 65;
        }
        while (std::getline(history, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            d::PleasureFactors factors{};
            std::string native_token;
            if (!read_double(row, factors.aggression_p7) ||
                !read_double(row, factors.stress_p6) ||
                !read_double(row, factors.tension_f5x) ||
                !read_double(row, factors.balance_p16) ||
                !read_double(row, factors.charm_p17) ||
                !read_double(row, factors.energy_p8) ||
                !read_double(row, factors.neuroticism_f9) ||
                !read_double(row, factors.extraversion_p26) ||
                !std::getline(row, native_token)) {
                std::cerr << "bad pleasure history row\n";
                return 65;
            }
            double native_value = 0.0;
            std::size_t used = 0;
            try {
                native_value = std::stod(native_token, &used);
            } catch (...) {
                used = 0;
            }
            const std::size_t dot = native_token.find('.');
            const bool six_digits = dot != std::string::npos &&
                dot != 0 && native_token.size() - dot - 1 == 6 &&
                std::all_of(native_token.begin(), native_token.begin() + dot,
                            [](char c) { return c >= '0' && c <= '9'; }) &&
                std::all_of(native_token.begin() + dot + 1, native_token.end(),
                            [](char c) { return c >= '0' && c <= '9'; });
            if (!six_digits || used != native_token.size() ||
                !std::isfinite(native_value)) {
                std::cerr << "bad pleasure history native token\n";
                return 65;
            }
            const double actual = d::pleasure(factors);
            const double error = std::fabs(actual - native_value);
            if (!std::isfinite(error) || error > 1.0e-6) {
                std::cerr << "FAIL pleasure history row " << pleasure_rows << "\n";
                return 1;
            }
            char rendered[64];
            std::snprintf(rendered, sizeof rendered, "%.6f", actual);
            if (native_token == rendered) {
                ++pleasure_text_matches;
            }
            const float actual32 = static_cast<float>(actual);
            const float native32 = static_cast<float>(native_value);
            std::uint32_t actual_bits = 0;
            std::uint32_t native_bits = 0;
            std::memcpy(&actual_bits, &actual32, sizeof actual_bits);
            std::memcpy(&native_bits, &native32, sizeof native_bits);
            if (actual_bits == native_bits) {
                ++pleasure_binary32_matches;
            }
            pleasure_history_worst = std::max(pleasure_history_worst, error);
            ++pleasure_rows;
        }
        if (pleasure_rows != 1896 || pleasure_text_matches != 1896 ||
            pleasure_binary32_matches != 1896) {
            std::cerr << "unexpected pleasure history counts\n";
            return 1;
        }
        checks += pleasure_rows;
    }
    std::size_t y_history_rows = 0;
    if (argc >= 8) {
        std::ifstream history(argv[7]);
        if (!history || !std::getline(history, line) ||
            line != "index\traw_count\tanchor_count\tnative_y") {
            std::cerr << "bad mind distribution excess history header\n";
            return 65;
        }
        while (std::getline(history, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            double index = 0.0, raw = 0.0, anchor = 0.0;
            std::string native_y;
            if (!read_double(row, index) || !read_double(row, raw) ||
                !read_double(row, anchor) || !std::getline(row, native_y) ||
                index < 0.0 || index > 255.0 || index != std::floor(index)) {
                std::cerr << "bad mind distribution excess history row\n";
                return 65;
            }
            std::ostringstream text;
            text << std::fixed << std::setprecision(6)
                 << d::mind_distribution_y_display(static_cast<std::size_t>(index), raw, anchor);
            if (text.str() != native_y) {
                std::cerr << "FAIL mind distribution excess history row " << y_history_rows << "\n";
                return 1;
            }
            ++y_history_rows;
            checks += 1;
        }
        if (y_history_rows != 55) {
            std::cerr << "unexpected mind distribution excess history counts\n";
            return 1;
        }
    }
    std::size_t anchor_history_rows = 0;
    if (argc >= 9) {
        std::ifstream arrays(argv[8]);
        if (!arrays || !std::getline(arrays, line) || line.rfind("label\traw6\t", 0) != 0) {
            std::cerr << "bad mind distribution anchor arrays header\n";
            return 65;
        }
        while (std::getline(arrays, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            std::string label;
            if (!std::getline(row, label, '\t') || label.empty()) {
                std::cerr << "bad mind distribution anchor array label\n";
                return 65;
            }
            std::vector<double> raw(256, 0.0);
            for (std::size_t i = 6; i < 256; ++i) {
                if (!read_double(row, raw[i])) {
                    std::cerr << "bad mind distribution anchor array raw\n";
                    return 65;
                }
            }
            double anchor_index = 0.0, anchor_raw = 0.0;
            if (!read_double(row, anchor_index) || !read_double(row, anchor_raw) ||
                anchor_index < 6.0 || anchor_index > 255.0 ||
                anchor_index != std::floor(anchor_index)) {
                std::cerr << "bad mind distribution anchor array expectation\n";
                return 65;
            }
            const std::size_t selected = d::mind_distribution_anchor_index(raw.data(), raw.size());
            std::ostringstream at_anchor;
            at_anchor << std::fixed << std::setprecision(6);
            if (selected != d::mind_distribution_invalid_anchor) {
                at_anchor << d::mind_distribution_y_display_from_raw(raw.data(), raw.size(), selected);
            }
            if (selected != static_cast<std::size_t>(anchor_index) ||
                (selected != d::mind_distribution_invalid_anchor &&
                 raw[selected] != anchor_raw) ||
                selected == d::mind_distribution_invalid_anchor ||
                at_anchor.str() != "1.000000") {
                std::cerr << "FAIL mind distribution anchor history row " << anchor_history_rows << "\n";
                return 1;
            }
            ++anchor_history_rows;
            checks += 1;
        }
        if (anchor_history_rows != 7) {
            std::cerr << "unexpected mind distribution anchor history counts\n";
            return 1;
        }
    }
    if (argc >= 10) {
        const double invalid_fps[] = {0.0, -1.0,
            std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity()};
        if (!std::isnan(d::mind_distribution_base_display(256, 4.923414))) {
            std::cerr << "FAIL mind distribution base domain\n";
            return 1;
        }
        for (double fps : invalid_fps) {
            if (!std::isnan(d::mind_distribution_base_display(0, fps))) {
                std::cerr << "FAIL mind distribution base domain\n";
                return 1;
            }
        }
        checks += 1;
    }
    std::size_t base_history_rows = 0;
    std::size_t base_text_differences = 0;
    if (argc >= 10) {
        std::ifstream base(argv[9]);
        if (!base || !std::getline(base, line) ||
            line != "fps\tindex\tnative_y") {
            std::cerr << "bad mind distribution base history header\n";
            return 65;
        }
        while (std::getline(base, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            double fps = 0.0, index = 0.0;
            std::string native_y;
            if (!read_double(row, fps) || !read_double(row, index) ||
                !std::getline(row, native_y) || !(fps > 0.0) ||
                !std::isfinite(fps) || index < 0.0 || index > 255.0 ||
                index != std::floor(index)) {
                std::cerr << "bad mind distribution base history row\n";
                return 65;
            }
            std::ostringstream text;
            text << std::fixed << std::setprecision(6)
                 << d::mind_distribution_base_display(
                        static_cast<std::size_t>(index), fps);
            if (text.str() != native_y) {
                std::cerr << "FAIL mind distribution base history row "
                          << base_history_rows << " got=" << text.str()
                          << " native=" << native_y << "\n";
                return 1;
            }
            ++base_history_rows;
            checks += 1;
        }
        if (base_history_rows != 2304) {
            std::cerr << "unexpected mind distribution base history counts\n";
            return 1;
        }
        if (base_text_differences != 0) {
            std::cerr << "unexpected mind distribution base text differences\n";
            return 1;
        }
    }
    // Recovered ViewResult paths: concentration from raw FH_info/item/S and
    // brain fatigue from age plus the ten raw M factors.  The optional file
    // carries binary32 reference bits and the native two-decimal texts.
    std::size_t view_result_rows = 0;
    std::size_t view_result_brain_bits = 0;
    std::size_t view_result_brain_texts = 0;
    std::size_t view_result_concentration_bits = 0;
    std::size_t view_result_concentration_texts = 0;
    std::size_t view_result_state_rows = 0;
    std::size_t view_result_state_matches = 0;
    if (argc >= 11) {
        auto binary32_bits = [](double value) {
            const float narrowed = static_cast<float>(value);
            std::uint32_t bits = 0;
            std::memcpy(&bits, &narrowed, sizeof(bits));
            return bits;
        };
        auto two_decimals = [](double value) {
            std::ostringstream text;
            text << std::fixed << std::setprecision(2) << value;
            return text.str();
        };
        if (binary32_bits(d::concentration_value(0.0)) != 0x00000000u ||
            binary32_bits(d::concentration_value(1.0)) != 0x00000000u ||
            binary32_bits(d::concentration_value(0.65)) != 0x420c0000u ||
            binary32_bits(d::concentration_value(0.4)) != 0x428c0000u ||
            binary32_bits(d::concentration_value(0.8)) != 0x41a00000u ||
            binary32_bits(d::concentration_value(1.2)) != 0x00000000u ||
            binary32_bits(d::concentration_value(0.39)) != 0x428d8000u ||
            binary32_bits(d::concentration_value(0.64)) != 0x4211999au ||
            !std::isnan(d::concentration_value(
                std::numeric_limits<double>::quiet_NaN())) ||
            !std::isnan(d::concentration_value(
                std::numeric_limits<double>::infinity())) ||
            !std::isnan(d::concentration_value(
                -std::numeric_limits<double>::infinity()))) {
            std::cerr << "FAIL view result concentration boundaries\n";
            return 1;
        }
        checks += 1;

        const d::FatigueFactors one_unit{
            1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
        if (binary32_bits(d::brain_fatigue_level_view_result({one_unit, 19})) != 0xc12b8c63u ||
            binary32_bits(d::brain_fatigue_level_view_result({one_unit, 18})) != 0xc1a29dbdu ||
            binary32_bits(d::brain_fatigue_level_view_result({one_unit, 14})) != 0xc1a29dbdu ||
            binary32_bits(d::brain_fatigue_level_view_result({one_unit, 13})) != 0xc1764cbbu) {
            std::cerr << "FAIL view result brain fatigue age boundaries\n";
            return 1;
        }
        checks += 1;

        const d::FatigueFactors zeros{0.0, 0.0, 0.0, 0.0, 0.0,
                                      0.0, 0.0, 0.0, 0.0, 0.0};
        const d::FatigueFactors negatives{-1.0, -1.0, -1.0, -1.0, -1.0,
                                          -1.0, -1.0, -1.0, -1.0, -1.0};
        d::FatigueFactors nonfinite = one_unit;
        nonfinite.neuroticism_f9 = std::numeric_limits<double>::infinity();
        d::FatigueFactors nonfinite_first = one_unit;
        nonfinite_first.aggression_p7 = std::numeric_limits<double>::quiet_NaN();
        if (binary32_bits(d::brain_fatigue_level_view_result({zeros, 25})) != 0u ||
            binary32_bits(d::brain_fatigue_level_view_result({negatives, 25})) != 0u ||
            !std::isnan(d::brain_fatigue_level_view_result({nonfinite, 25})) ||
            !std::isnan(d::brain_fatigue_level_view_result({nonfinite_first, 25}))) {
            std::cerr << "FAIL view result brain fatigue domains\n";
            return 1;
        }
        checks += 1;

        std::ifstream view_result(argv[10]);
        if (!view_result || !std::getline(view_result, line) ||
            line != "age\tm0\tm1\tm2\tm3\tm4\tm5\tm6\tm7\tm8\tm9"
                    "\tfh_info_s\tbrain_f32_hex\tbrain_text"
                    "\tconcentration_f32_hex\tconcentration_text") {
            std::cerr << "bad view result derived history header\n";
            return 65;
        }
        while (std::getline(view_result, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            double age = 0.0;
            double m[10]{};
            double fh_info_s = 0.0;
            std::string brain_hex, brain_text, concentration_hex, concentration_text;
            if (!read_double(row, age) || age < -2147483648.0 ||
                age > 2147483647.0 || age != std::floor(age)) {
                std::cerr << "bad view result derived history row\n";
                return 65;
            }
            for (double& value : m) {
                if (!read_double(row, value)) {
                    std::cerr << "bad view result derived history row\n";
                    return 65;
                }
            }
            if (!read_double(row, fh_info_s) ||
                !std::getline(row, brain_hex, '\t') ||
                !std::getline(row, brain_text, '\t') ||
                !std::getline(row, concentration_hex, '\t') ||
                !std::getline(row, concentration_text) ||
                brain_hex.size() != 8 || concentration_hex.size() != 8) {
                std::cerr << "bad view result derived history row\n";
                return 65;
            }
            std::uint32_t expected_brain = 0, expected_concentration = 0;
            try {
                std::size_t used_brain = 0, used_concentration = 0;
                expected_brain = static_cast<std::uint32_t>(
                    std::stoul(brain_hex, &used_brain, 16));
                expected_concentration = static_cast<std::uint32_t>(
                    std::stoul(concentration_hex, &used_concentration, 16));
                if (used_brain != brain_hex.size() ||
                    used_concentration != concentration_hex.size()) {
                    std::cerr << "bad view result derived history row\n";
                    return 65;
                }
            } catch (...) {
                std::cerr << "bad view result derived history row\n";
                return 65;
            }
            const d::FatigueFactors factors{
                m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9]};
            const double brain_raw = d::brain_fatigue_level_view_result(
                {factors, static_cast<int>(age)});
            const double concentration_raw = d::concentration_value(fh_info_s);
            if (binary32_bits(brain_raw) == expected_brain) {
                ++view_result_brain_bits;
            } else {
                std::cerr << "FAIL view result brain binary32 history row "
                          << view_result_rows << "\n";
                return 1;
            }
            if (two_decimals(brain_raw) == brain_text) {
                ++view_result_brain_texts;
            } else {
                std::cerr << "FAIL view result brain text history row "
                          << view_result_rows << "\n";
                return 1;
            }
            if (binary32_bits(concentration_raw) == expected_concentration) {
                ++view_result_concentration_bits;
            } else {
                std::cerr << "FAIL view result concentration binary32 history row "
                          << view_result_rows << "\n";
                return 1;
            }
            if (two_decimals(concentration_raw) == concentration_text) {
                ++view_result_concentration_texts;
            } else {
                std::cerr << "FAIL view result concentration text history row "
                          << view_result_rows << "\n";
                return 1;
            }
            ++view_result_rows;
            checks += 4;
        }
        if (view_result_rows != 1896 || view_result_brain_bits != view_result_rows ||
            view_result_brain_texts != view_result_rows ||
            view_result_concentration_bits != view_result_rows ||
            view_result_concentration_texts != view_result_rows) {
            std::cerr << "unexpected view result derived history counts\n";
            return 1;
        }
    }
    if (argc >= 12) {
        // Raw vs displayed Level is deliberately contrasted here. The new
        // classifier consumes the raw stored value; the legacy fatigue_state
        // continues to expose its historical interface unchanged.
        if (d::brain_fatigue_state_view_result(-5.003590106964111) != d::FatigueState::Attention ||
            d::brain_fatigue_state_view_result(-5.0) != d::FatigueState::Fatigue ||
            d::brain_fatigue_state_view_result(-4.981785297393799) != d::FatigueState::Fatigue ||
            d::brain_fatigue_state_view_result(-2.013251781463623) != d::FatigueState::Fatigue ||
            d::brain_fatigue_state_view_result(-2.0) != d::FatigueState::Healthy ||
            d::brain_fatigue_state_view_result(-0.002449731109663844) != d::FatigueState::Healthy ||
            d::brain_fatigue_state_view_result(0.0) != d::FatigueState::Excellent ||
            d::brain_fatigue_state_view_result(0.0010313161183148623) != d::FatigueState::Excellent) {
            std::cerr << "FAIL view result brain state raw boundaries\n";
            return 1;
        }
        checks += 1;
        if (d::brain_fatigue_state_view_result(std::numeric_limits<double>::quiet_NaN()) != d::FatigueState::Unknown ||
            d::brain_fatigue_state_view_result(std::numeric_limits<double>::infinity()) != d::FatigueState::Unknown ||
            d::brain_fatigue_state_view_result(-std::numeric_limits<double>::infinity()) != d::FatigueState::Unknown) {
            std::cerr << "FAIL view result brain state nonfinite domain\n";
            return 1;
        }
        checks += 1;

        std::ifstream brain_state(argv[11]);
        if (!brain_state || !std::getline(brain_state, line) ||
            line != "brain_f32_hex\tnative_state") {
            std::cerr << "bad view result brain state history header\n";
            return 65;
        }
        while (std::getline(brain_state, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            std::string raw_hex, state_token;
            if (!std::getline(row, raw_hex, '\t') ||
                !std::getline(row, state_token) || raw_hex.size() != 8) {
                std::cerr << "bad view result brain state history row\n";
                return 65;
            }
            std::uint32_t raw_bits = 0;
            d::FatigueState expected_state = d::FatigueState::Unknown;
            try {
                std::size_t used = 0;
                raw_bits = static_cast<std::uint32_t>(std::stoul(raw_hex, &used, 16));
                if (used != raw_hex.size()) {
                    std::cerr << "bad view result brain state history row\n";
                    return 65;
                }
            } catch (...) {
                std::cerr << "bad view result brain state history row\n";
                return 65;
            }
            if (state_token == "attention") expected_state = d::FatigueState::Attention;
            else if (state_token == "fatigue") expected_state = d::FatigueState::Fatigue;
            else if (state_token == "healthy") expected_state = d::FatigueState::Healthy;
            else if (state_token == "excellent") expected_state = d::FatigueState::Excellent;
            else {
                std::cerr << "bad view result brain state history token\n";
                return 65;
            }
            const float stored = [raw_bits]() {
                float value = 0.0f;
                std::memcpy(&value, &raw_bits, sizeof(value));
                return value;
            }();
            if (!std::isfinite(stored) ||
                d::brain_fatigue_state_view_result(static_cast<double>(stored)) != expected_state) {
                std::cerr << "FAIL view result brain state history row "
                          << view_result_state_rows << "\n";
                return 1;
            }
            ++view_result_state_matches;
            ++view_result_state_rows;
            checks += 1;
        }
        if (view_result_state_rows != 1896 ||
            view_result_state_matches != view_result_state_rows) {
            std::cerr << "unexpected view result brain state history counts\n";
            return 1;
        }
    }
    if (argc >= 13) {
        std::vector<std::int32_t> synthetic_ha(256, 0);
        synthetic_ha[0] = 25;
        synthetic_ha[1] = 50;
        synthetic_ha[5] = 75;
        synthetic_ha[10] = 100;
        if (!close(d::mind_distribution_y_display_from_fh_ha(0, synthetic_ha.data(), synthetic_ha.size()), 0.25, 0.0) ||
            !close(d::mind_distribution_y_display_from_fh_ha(1, synthetic_ha.data(), synthetic_ha.size()), 0.5, 0.0) ||
            !close(d::mind_distribution_y_display_from_fh_ha(5, synthetic_ha.data(), synthetic_ha.size()), 0.75, 0.0) ||
            !close(d::mind_distribution_y_display_from_fh_ha(10, synthetic_ha.data(), synthetic_ha.size()), 1.0, 0.0) ||
            !close(d::mind_distribution_y_display_from_fh_ha(255, synthetic_ha.data(), synthetic_ha.size()), 0.0, 0.0)) {
            std::cerr << "FAIL mind distribution FH synthetic normalization or low-bin behavior\n";
            return 1;
        }
        checks += 1;
        const double nan = std::numeric_limits<double>::quiet_NaN();
        std::vector<std::int32_t> zero_ha(256, 0);
        std::vector<std::int32_t> negative_ha = synthetic_ha;
        negative_ha[200] = -1;
        if (!std::isnan(d::mind_distribution_y_display_from_fh_ha(0, synthetic_ha.data(), 255)) ||
            !std::isnan(d::mind_distribution_y_display_from_fh_ha(0, synthetic_ha.data(), 257)) ||
            !std::isnan(d::mind_distribution_y_display_from_fh_ha(256, synthetic_ha.data(), synthetic_ha.size())) ||
            !std::isnan(d::mind_distribution_y_display_from_fh_ha(0, nullptr, synthetic_ha.size())) ||
            !std::isnan(d::mind_distribution_y_display_from_fh_ha(0, zero_ha.data(), zero_ha.size())) ||
            !std::isnan(d::mind_distribution_y_display_from_fh_ha(0, negative_ha.data(), negative_ha.size()))) {
            std::cerr << "FAIL mind distribution FH invalid domain\n";
            return 1;
        }
        checks += 1;

        std::ifstream fh_vectors(argv[12]);
        if (!fh_vectors || !std::getline(fh_vectors, line) ||
            line != "parsed_ha\tnative_y") {
            std::cerr << "bad mind distribution FH vectors header\n";
            return 65;
        }
        std::vector<std::int32_t> curve_ha(256, 0);
        std::vector<std::string> curve_native(256);
        std::size_t fh_point = 0;
        while (std::getline(fh_vectors, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            std::string ha_token, native_y;
            if (!std::getline(row, ha_token, '\t') || !std::getline(row, native_y) ||
                ha_token.empty() || native_y.empty()) {
                std::cerr << "bad mind distribution FH vectors row\n";
                return 65;
            }
            try {
                std::size_t used = 0;
                const long long value = std::stoll(ha_token, &used);
                if (used != ha_token.size() || value < 0 || value > 2147483647LL) {
                    std::cerr << "bad mind distribution FH parsed_ha\n";
                    return 65;
                }
                curve_ha[fh_point] = static_cast<std::int32_t>(value);
            } catch (...) {
                std::cerr << "bad mind distribution FH parsed_ha\n";
                return 65;
            }
            curve_native[fh_point] = native_y;
            ++fh_rows;
            ++fh_point;
            if (fh_point == 256) {
                for (std::size_t index = 0; index < curve_ha.size(); ++index) {
                    const double actual = d::mind_distribution_y_display_from_fh_ha(
                        index, curve_ha.data(), curve_ha.size());
                    std::ostringstream formatted;
                    formatted << std::fixed << std::setprecision(6) << actual;
                    if (formatted.str() != curve_native[index]) {
                        std::cerr << "FAIL mind distribution FH curve " << fh_curves
                                  << " index " << index << " got=" << formatted.str()
                                  << " native=" << curve_native[index] << "\n";
                        return 1;
                    }
                    ++fh_matches;
                    checks += 1;
                }
                ++fh_curves;
                fh_point = 0;
            }
        }
        if (fh_point != 0 || fh_curves != 1896 || fh_rows != 485376 ||
            fh_matches != fh_rows) {
            std::cerr << "unexpected mind distribution FH history counts\n";
            return 1;
        }
    }
    std::size_t examination_rows = 0;
    std::size_t examination_matches = 0;
    if (argc >= 14) {
        namespace d = vibra::portable::derived;
        using ClassInputs = d::ExaminationViewResultInputs;
        const d::FatigueFactors zero_factors{
            0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
        // With zero factors the recovered softmax starts at index 9.  Its
        // information guard uses strict <30f and <=0f on binary32-widened
        // scaled fields; equality at 30 is therefore retained as class 1.
        const float below_thirty = std::nextafter(30.0f, 0.0f);
        if (d::examination_class_id_view_result({zero_factors, 0.0, 0.0, 0.0}) != 0 ||
            d::examination_class_id_view_result({zero_factors, 0.0, 30.0, 30.0}) != 1 ||
            d::examination_class_id_view_result({zero_factors, 0.0, 0.0, 30.0}) != 0 ||
            d::examination_class_id_view_result(
                {zero_factors, 0.0, 31.0, static_cast<double>(below_thirty)}) != 0 ||
            d::examination_class_id_view_result({zero_factors, 0.0, 31.0, 30.0}) != 1) {
            std::cerr << "FAIL view result examination information thresholds\n";
            return 1;
        }
        checks += 1;

        // Index 6 row (sorted position 3): start at 8 after balance
        // adjustment.  Exactly 51f and 50.999996185302734 do not adjust;
        // 51.000003814697266 is the next binary32 above and maps to 8.
        ClassInputs balance_input{
            {32.6811, 28.5498, 36.2089, 31.6825, 57.8747, 74.1452,
             13.1522, 60.6431, 17.5742, 15.9729},
            0.609183, 43.77459716796875, 55.13565444946289};
        if (d::examination_class_id_view_result(balance_input) != 8 ||
            (balance_input.factors.balance_p16 = 50.999996185302734,
             d::examination_class_id_view_result(balance_input)) != 4 ||
            (balance_input.factors.balance_p16 = 51.0,
             d::examination_class_id_view_result(balance_input)) != 4 ||
            (balance_input.factors.balance_p16 = 51.000003814697266,
             d::examination_class_id_view_result(balance_input)) != 8) {
            std::cerr << "FAIL view result examination balance threshold\n";
            return 1;
        }
        checks += 1;

        // Index 7 row (sorted position 37): strict stress <38f adjustment.
        ClassInputs stress_input{
            {39.3543, 38.9564, 30.5811, 36.8172, 60.9236, 61.1425,
             16.8941, 61.5413, 20.6924, 17.226},
            0.624568, 31.2887020111084, 40.18124008178711};
        if (d::examination_class_id_view_result(stress_input) != 3 ||
            (stress_input.factors.stress_p6 = 37.999996185302734,
             d::examination_class_id_view_result(stress_input)) != 8 ||
            (stress_input.factors.stress_p6 = 38.0,
             d::examination_class_id_view_result(stress_input)) != 3 ||
            (stress_input.factors.stress_p6 = 38.000003814697266,
             d::examination_class_id_view_result(stress_input)) != 3) {
            std::cerr << "FAIL view result examination stress threshold\n";
            return 1;
        }
        checks += 1;

        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        ClassInputs bad = balance_input;
        bad.factors.balance_p16 = nan;
        bool invalid_ok = d::examination_class_id_view_result(bad) ==
                          d::examination_class_id_invalid;
        bad = balance_input;
        bad.factors.depression_f6 = inf;
        invalid_ok = invalid_ok && d::examination_class_id_view_result(bad) ==
                                       d::examination_class_id_invalid;
        bad = balance_input;
        bad.fh_info_s = nan;
        invalid_ok = invalid_ok && d::examination_class_id_view_result(bad) ==
                                       d::examination_class_id_invalid;
        bad = balance_input;
        bad.information_minimum_scaled = inf;
        invalid_ok = invalid_ok && d::examination_class_id_view_result(bad) ==
                                       d::examination_class_id_invalid;
        bad = balance_input;
        bad.information_mean_scaled = -inf;
        invalid_ok = invalid_ok && d::examination_class_id_view_result(bad) ==
                                       d::examination_class_id_invalid;
        bad = {d::FatigueFactors{
                   1e308, 1e308, 1e308, 1e308, 1e308, 1e308,
                   1e308, 1e308, 1e308, 1e308},
             0.0, 1.0, 1.0};
        invalid_ok = invalid_ok && d::examination_class_id_view_result(bad) ==
                                       d::examination_class_id_invalid;
        if (!invalid_ok || d::examination_class_id_invalid != -1) {
            std::cerr << "FAIL view result examination invalid domain\n";
            return 1;
        }
        checks += 1;

        std::ifstream examination(argv[13]);
        if (!examination || !std::getline(examination, line) ||
            line != "m0\tm1\tm2\tm3\tm4\tm5\tm6\tm7\tm8\tm9\tfh_info_s"
                    "\tinformation_min100\tinformation_mean100\tnative_class_id") {
            std::cerr << "bad view result examination history header\n";
            return 65;
        }
        while (std::getline(examination, line)) {
            if (line.empty()) continue;
            std::istringstream row(line);
            double m[10]{};
            double fh_info_s = 0.0, minimum100 = 0.0, mean100 = 0.0;
            bool valid_numbers = true;
            for (double& value : m) valid_numbers = valid_numbers && read_double(row, value);
            valid_numbers = valid_numbers && read_double(row, fh_info_s) &&
                            read_double(row, minimum100) && read_double(row, mean100);
            std::string native_token;
            int native = d::examination_class_id_invalid;
            if (!valid_numbers || !std::getline(row, native_token)) {
                std::cerr << "bad view result examination history row\n";
                return 65;
            }
            try {
                std::size_t used = 0;
                native = std::stoi(native_token, &used);
                if (used != native_token.size() || native < 0 || native > 10) {
                    std::cerr << "bad view result examination native class\n";
                    return 65;
                }
            } catch (...) {
                std::cerr << "bad view result examination native class\n";
                return 65;
            }
            const d::FatigueFactors factors{
                m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9]};
            const int actual = d::examination_class_id_view_result(
                {factors, fh_info_s, minimum100, mean100});
            if (actual != native) {
                std::cerr << "FAIL view result examination history row "
                          << examination_rows << " got=" << actual
                          << " native=" << native << "\n";
                return 1;
            }
            ++examination_matches;
            ++examination_rows;
            checks += 1;
        }
        if (examination_rows != 1896 || examination_matches != examination_rows) {
            std::cerr << "unexpected view result examination history counts\n";
            return 1;
        }
    }
    std::size_t energy_curve_rows = 0;
    std::size_t energy_curve_matches = 0;
    if (argc >= 15) {
        // Discriminating finite inputs: narrowing before scaling gives two
        // different six-decimal strings from both raw-double and float-product
        // alternatives.
        const auto representative = d::energy_curve_point(3.9876543, 5.1234567);
        if (!close(representative.energy_x, 51.234564781188965, 1e-12) ||
            !close(representative.information_y, 398.7654209136963, 1e-12)) {
            std::cerr << "FAIL recovered energy curve widening arithmetic\n";
            return 1;
        }
        checks += 2;
        char energy_text[64];
        char information_text[64];
        std::snprintf(energy_text, sizeof energy_text, "%.6f", representative.energy_x);
        std::snprintf(information_text, sizeof information_text, "%.6f",
                      representative.information_y);
        if (std::string(energy_text) != "51.234565" ||
            std::string(information_text) != "398.765421") {
            std::cerr << "FAIL recovered energy curve binary64 scaling text\n";
            return 1;
        }
        checks += 2;
        const auto zero_point = d::energy_curve_point(0.0, 0.0);
        if (zero_point.energy_x != 0.0 || zero_point.information_y != 0.0) {
            std::cerr << "FAIL recovered energy curve zero frame\n";
            return 1;
        }
        checks += 2;
        const double nonfinite_inputs[][2] = {
            {std::numeric_limits<double>::quiet_NaN(), 5.0},
            {3.0, std::numeric_limits<double>::infinity()},
            {3.0, 1e100},
            {1e100, 5.0},
        };
        for (const auto& input : nonfinite_inputs) {
            const auto outside = d::energy_curve_point(input[0], input[1]);
            if (!std::isnan(outside.energy_x) || !std::isnan(outside.information_y)) {
                std::cerr << "FAIL recovered energy curve outside-domain NaN\n";
                return 1;
            }
            checks += 2;
        }
        std::ifstream energy_input(argv[14]);
        if (!energy_input) {
            std::cerr << "cannot open energy curve points: " << argv[14] << "\n";
            return 66;
        }
        std::string energy_header;
        if (!std::getline(energy_input, energy_header) ||
            energy_header != "report_index\tpoint_index\te1_raw\ti1_raw\tnative_x\tnative_y") {
            std::cerr << "FAIL energy curve points header\n";
            return 1;
        }
        while (std::getline(energy_input, line)) {
            std::istringstream energy_stream(line);
            std::size_t report_index = 0;
            std::size_t point_index = 0;
            double e1_raw = 0.0;
            double i1_raw = 0.0;
            std::string native_x;
            std::string native_y;
            std::string extra;
            if (!(energy_stream >> report_index >> point_index >> e1_raw >> i1_raw >>
                  native_x >> native_y) || (energy_stream >> extra)) {
                std::cerr << "FAIL malformed energy curve point row " << energy_curve_rows << "\n";
                return 1;
            }
            if (point_index != energy_curve_rows % 21 ||
                report_index != energy_curve_rows / 21) {
                std::cerr << "FAIL energy curve point order row " << energy_curve_rows << "\n";
                return 1;
            }
            const auto actual = d::energy_curve_point(i1_raw, e1_raw);
            std::snprintf(energy_text, sizeof energy_text, "%.6f", actual.energy_x);
            std::snprintf(information_text, sizeof information_text, "%.6f", actual.information_y);
            if (std::string(energy_text) != native_x || std::string(information_text) != native_y) {
                std::cerr << "FAIL energy curve point history row " << energy_curve_rows
                          << " got=" << energy_text << "," << information_text
                          << " native=" << native_x << "," << native_y << "\n";
                return 1;
            }
            ++energy_curve_matches;
            ++energy_curve_rows;
            checks += 2;
        }
        if (energy_curve_rows != 39816 || energy_curve_matches != energy_curve_rows ||
            energy_curve_rows / 21 != 1896) {
            std::cerr << "unexpected recovered energy curve history counts\n";
            return 1;
        }
    }
    std::size_t reference_curve_rows = 0;
    std::size_t reference_curve_matches = 0;
    if (argc >= 16) {
        const double half = d::normal_cdf_percent(0.0);
        const double upper = d::normal_cdf_percent(1e100);
        const double lower = d::normal_cdf_percent(-1e100);
        if (half != 50.0 || upper != 100.0 || lower != 0.0 ||
            !std::isnan(d::normal_cdf_percent(std::numeric_limits<double>::quiet_NaN()))) {
            std::cerr << "FAIL normal CDF central, tail, or NaN behavior\n";
            return 1;
        }
        checks += 4;
        struct FixedReferencePoint {
            d::FatigueState state;
            std::size_t index;
            std::uint32_t x_bits;
            std::uint32_t y_bits;
        };
        const FixedReferencePoint fixed_points[] = {
            {d::FatigueState::Attention, 20, 0xc0a00004u, 0x3f973f8fu},
            {d::FatigueState::Fatigue, 0, 0xc0a00000u, 0x3f973fa8u},
            {d::FatigueState::Healthy, 20, 0x34a80000u, 0x42768625u},
            {d::FatigueState::Excellent, 50, 0x409ffffbu, 0x42c791b5u},
        };
        for (const auto& point : fixed_points) {
            const auto value = d::brain_fatigue_reference_point(point.state, point.index);
            const float actual_x = static_cast<float>(value.x);
            const float actual_y = static_cast<float>(value.y);
            std::uint32_t x_bits = 0, y_bits = 0;
            std::memcpy(&x_bits, &actual_x, sizeof x_bits);
            std::memcpy(&y_bits, &actual_y, sizeof y_bits);
            if (x_bits != point.x_bits || y_bits != point.y_bits) {
                std::cerr << "FAIL normal reference curve synthetic boundary point\n";
                return 1;
            }
            checks += 2;
        }
        const d::FatigueState invalid_states[] = {
            d::FatigueState::Unknown, static_cast<d::FatigueState>(99),
        };
        for (const auto state : invalid_states) {
            const auto invalid = d::brain_fatigue_reference_point(state, 0);
            if (!std::isnan(invalid.x) || !std::isnan(invalid.y)) {
                std::cerr << "FAIL normal reference curve unknown state\n";
                return 1;
            }
            checks += 2;
        }
        const std::size_t point_counts[] = {21, 31, 21, 51};
        const d::FatigueState valid_states[] = {
            d::FatigueState::Attention, d::FatigueState::Fatigue,
            d::FatigueState::Healthy, d::FatigueState::Excellent,
        };
        for (std::size_t state_index = 0; state_index < 4; ++state_index) {
            const auto outside = d::brain_fatigue_reference_point(
                valid_states[state_index], point_counts[state_index]);
            if (!std::isnan(outside.x) || !std::isnan(outside.y)) {
                std::cerr << "FAIL normal reference curve out-of-range index\n";
                return 1;
            }
            checks += 2;
        }
        std::ifstream reference_input(argv[15]);
        if (!reference_input) {
            std::cerr << "cannot open normal reference curves: " << argv[15] << "\n";
            return 66;
        }
        std::string reference_header;
        if (!std::getline(reference_input, reference_header) ||
            reference_header !=
                "state\ttitle\tindex\tx_f32_hex\ty_f32_hex\tnative_x\tnative_y") {
            std::cerr << "FAIL normal reference curve header\n";
            return 1;
        }
        while (std::getline(reference_input, line)) {
            std::istringstream row_stream(line);
            std::string state_token, title_token, x_hex, y_hex;
            std::string native_x, native_y, extra;
            std::size_t point_index = 0;
            if (!(row_stream >> state_token >> title_token >> point_index >>
                  x_hex >> y_hex >> native_x >> native_y) || (row_stream >> extra)) {
                std::cerr << "FAIL malformed normal reference curve row "
                          << reference_curve_rows << "\n";
                return 1;
            }
            d::FatigueState state = d::FatigueState::Unknown;
            std::string expected_title;
            std::size_t expected_count = 0;
            std::size_t state_start = 0;
            if (state_token == "attention") {
                state = d::FatigueState::Attention;
                expected_title = "关注";
                expected_count = 21;
                state_start = 0;
            } else if (state_token == "fatigue") {
                state = d::FatigueState::Fatigue;
                expected_title = "疲劳";
                expected_count = 31;
                state_start = 21;
            } else if (state_token == "healthy") {
                state = d::FatigueState::Healthy;
                expected_title = "健康";
                expected_count = 21;
                state_start = 52;
            } else if (state_token == "excellent") {
                state = d::FatigueState::Excellent;
                expected_title = "极佳";
                expected_count = 51;
                state_start = 73;
            } else {
                std::cerr << "FAIL normal reference curve unknown state token\n";
                return 1;
            }
            if (title_token != expected_title || point_index >= expected_count ||
                reference_curve_rows != state_start + point_index) {
                std::cerr << "FAIL normal reference curve row order "
                          << reference_curve_rows << "\n";
                return 1;
            }
            std::uint32_t expected_x_bits = 0, expected_y_bits = 0;
            try {
                std::size_t x_used = 0, y_used = 0;
                if (x_hex.size() != 8 || y_hex.size() != 8) {
                    throw std::invalid_argument("hex width");
                }
                expected_x_bits = static_cast<std::uint32_t>(std::stoul(x_hex, &x_used, 16));
                expected_y_bits = static_cast<std::uint32_t>(std::stoul(y_hex, &y_used, 16));
                if (x_used != 8 || y_used != 8) {
                    throw std::invalid_argument("hex suffix");
                }
            } catch (...) {
                std::cerr << "FAIL malformed normal reference curve hex row "
                          << reference_curve_rows << "\n";
                return 1;
            }
            const auto actual = d::brain_fatigue_reference_point(state, point_index);
            const float actual_x = static_cast<float>(actual.x);
            const float actual_y = static_cast<float>(actual.y);
            std::uint32_t actual_x_bits = 0, actual_y_bits = 0;
            std::memcpy(&actual_x_bits, &actual_x, sizeof actual_x_bits);
            std::memcpy(&actual_y_bits, &actual_y, sizeof actual_y_bits);
            if (actual_x_bits != expected_x_bits || actual_y_bits != expected_y_bits) {
                std::cerr << "FAIL normal reference curve binary32 history row "
                          << reference_curve_rows << " got=" << std::hex
                          << actual_x_bits << "," << actual_y_bits << " expected="
                          << expected_x_bits << "," << expected_y_bits << std::dec << "\n";
                return 1;
            }
            checks += 2;
            char actual_x_text[64], actual_y_text[64];
            std::snprintf(actual_x_text, sizeof actual_x_text, "%.1f", actual.x);
            std::snprintf(actual_y_text, sizeof actual_y_text, "%.6f", actual.y);
            if (std::string(actual_x_text) != native_x ||
                std::string(actual_y_text) != native_y) {
                std::cerr << "FAIL normal reference curve text history row "
                          << reference_curve_rows << " got=" << actual_x_text << ","
                          << actual_y_text << " native=" << native_x << "," << native_y << "\n";
                return 1;
            }
            checks += 2;
            ++reference_curve_matches;
            ++reference_curve_rows;
        }
        if (reference_curve_rows != 124 || reference_curve_matches != reference_curve_rows) {
            std::cerr << "unexpected normal reference curve history counts\n";
            return 1;
        }
    }
    std::size_t vitality_reference_rows = 0, vitality_reference_matches = 0;
    std::size_t concentration_reference_rows = 0, concentration_reference_matches = 0;
    if (argc >= 17) {
        struct VitalityFixedPoint {
            d::VitalityState state;
            std::size_t index;
            std::uint32_t x_bits;
            std::uint32_t y_bits;
        };
        const VitalityFixedPoint vitality_points[] = {
            {d::VitalityState::Low, 0, 0x00000000u, 0x3b46219eu},
            {d::VitalityState::Low, 20, 0x3f800001u, 0x41250f52u},
            {d::VitalityState::Normal, 0, 0x3f800000u, 0x41250f4bu},
            {d::VitalityState::Normal, 20, 0x3ffffff8u, 0x42ba34cau},
            {d::VitalityState::High, 0, 0x40000000u, 0x42ba34ceu},
            {d::VitalityState::High, 20, 0x403ffffcu, 0x42c7ff68u},
        };
        for (const auto& point : vitality_points) {
            const auto value = d::vitality_reference_point(point.state, point.index);
            const float actual_x = static_cast<float>(value.x);
            const float actual_y = static_cast<float>(value.y);
            std::uint32_t x_bits = 0, y_bits = 0;
            std::memcpy(&x_bits, &actual_x, sizeof x_bits);
            std::memcpy(&y_bits, &actual_y, sizeof y_bits);
            if (x_bits != point.x_bits || y_bits != point.y_bits) {
                std::cerr << "FAIL vitality reference curve synthetic lattice endpoint\n";
                return 1;
            }
            checks += 2;
        }
        struct ConcentrationFixedPoint {
            d::ConcentrationState state;
            std::size_t index;
            std::uint32_t x_bits;
            std::uint32_t y_bits;
        };
        const ConcentrationFixedPoint concentration_points[] = {
            {d::ConcentrationState::Low, 0, 0x00000000u, 0x3f9b8f84u},
            {d::ConcentrationState::Low, 35, 0x420c0000u, 0x41c7b2dau},
            {d::ConcentrationState::Normal, 0, 0x420c0000u, 0x41c7b2dau},
            {d::ConcentrationState::Normal, 35, 0x428c0000u, 0x42a33c63u},
            {d::ConcentrationState::High, 0, 0x428c0000u, 0x42a33c63u},
            {d::ConcentrationState::High, 30, 0x42c80000u, 0x42c591c2u},
        };
        for (const auto& point : concentration_points) {
            const auto value = d::concentration_reference_point(point.state, point.index);
            const float actual_x = static_cast<float>(value.x);
            const float actual_y = static_cast<float>(value.y);
            std::uint32_t x_bits = 0, y_bits = 0;
            std::memcpy(&x_bits, &actual_x, sizeof x_bits);
            std::memcpy(&y_bits, &actual_y, sizeof y_bits);
            if (x_bits != point.x_bits || y_bits != point.y_bits) {
                std::cerr << "FAIL concentration reference curve synthetic boundary point\n";
                return 1;
            }
            checks += 2;
        }
        const d::VitalityState invalid_vitality_states[] = {
            d::VitalityState::Unknown, static_cast<d::VitalityState>(99),
        };
        for (const auto state : invalid_vitality_states) {
            const auto invalid = d::vitality_reference_point(state, 0);
            if (!std::isnan(invalid.x) || !std::isnan(invalid.y)) {
                std::cerr << "FAIL vitality reference curve unknown state\n";
                return 1;
            }
            checks += 2;
        }
        const d::ConcentrationState invalid_concentration_states[] = {
            d::ConcentrationState::Unknown, static_cast<d::ConcentrationState>(99),
        };
        for (const auto state : invalid_concentration_states) {
            const auto invalid = d::concentration_reference_point(state, 0);
            if (!std::isnan(invalid.x) || !std::isnan(invalid.y)) {
                std::cerr << "FAIL concentration reference curve unknown state\n";
                return 1;
            }
            checks += 2;
        }
        const std::size_t vitality_point_counts[] = {21, 21, 21};
        const d::VitalityState vitality_states[] = {
            d::VitalityState::Low, d::VitalityState::Normal, d::VitalityState::High,
        };
        for (std::size_t i = 0; i < 3; ++i) {
            const auto outside = d::vitality_reference_point(vitality_states[i], vitality_point_counts[i]);
            if (!std::isnan(outside.x) || !std::isnan(outside.y)) {
                std::cerr << "FAIL vitality reference curve out-of-range index\n";
                return 1;
            }
            checks += 2;
        }
        const std::size_t concentration_point_counts[] = {36, 36, 31};
        const d::ConcentrationState concentration_states[] = {
            d::ConcentrationState::Low, d::ConcentrationState::Normal, d::ConcentrationState::High,
        };
        for (std::size_t i = 0; i < 3; ++i) {
            const auto outside = d::concentration_reference_point(
                concentration_states[i], concentration_point_counts[i]);
            if (!std::isnan(outside.x) || !std::isnan(outside.y)) {
                std::cerr << "FAIL concentration reference curve out-of-range index\n";
                return 1;
            }
            checks += 2;
        }
        std::ifstream vc_input(argv[16]);
        if (!vc_input) {
            std::cerr << "cannot open vitality/concentration reference curves: " << argv[16] << "\n";
            return 66;
        }
        std::string vc_header;
        if (!std::getline(vc_input, vc_header) ||
            vc_header !=
                "panel\tstate\ttitle\tindex\tx_f32_hex\ty_f32_hex\tnative_x\tnative_y") {
            std::cerr << "FAIL vitality/concentration reference curve header\n";
            return 1;
        }
        std::size_t vc_rows = 0;
        while (std::getline(vc_input, line)) {
            std::istringstream row_stream(line);
            std::string panel_token, state_token, title_token, x_hex, y_hex;
            std::string native_x, native_y, extra;
            std::size_t point_index = 0;
            if (!(row_stream >> panel_token >> state_token >> title_token >> point_index >>
                  x_hex >> y_hex >> native_x >> native_y) || (row_stream >> extra)) {
                std::cerr << "FAIL malformed vitality/concentration reference curve row "
                          << vc_rows << "\n";
                return 1;
            }
            d::VitalityState v_state = d::VitalityState::Unknown;
            d::ConcentrationState c_state = d::ConcentrationState::Unknown;
            std::string expected_title;
            std::size_t expected_count = 0;
            std::size_t state_start = 0;
            if (panel_token == "Vitality") {
                if (state_token == "low") {
                    v_state = d::VitalityState::Low;
                    expected_title = "\xe4\xbd\x8e";
                    expected_count = 21;
                    state_start = 0;
                } else if (state_token == "normal") {
                    v_state = d::VitalityState::Normal;
                    expected_title = "\xe6\xad\xa3\xe5\xb8\xb8";
                    expected_count = 21;
                    state_start = 21;
                } else if (state_token == "high") {
                    v_state = d::VitalityState::High;
                    expected_title = "\xe9\xab\x98";
                    expected_count = 21;
                    state_start = 42;
                } else {
                    std::cerr << "FAIL vitality reference curve unknown state token\n";
                    return 1;
                }
            } else if (panel_token == "Concentration") {
                if (state_token == "low") {
                    c_state = d::ConcentrationState::Low;
                    expected_title = "\xe4\xbd\x8e";
                    expected_count = 36;
                    state_start = 63;
                } else if (state_token == "normal") {
                    c_state = d::ConcentrationState::Normal;
                    expected_title = "\xe6\xad\xa3\xe5\xb8\xb8";
                    expected_count = 36;
                    state_start = 99;
                } else if (state_token == "high") {
                    c_state = d::ConcentrationState::High;
                    expected_title = "\xe9\xab\x98";
                    expected_count = 31;
                    state_start = 135;
                } else {
                    std::cerr << "FAIL concentration reference curve unknown state token\n";
                    return 1;
                }
            } else {
                std::cerr << "FAIL reference curve unknown panel token\n";
                return 1;
            }
            if (title_token != expected_title || point_index >= expected_count ||
                vc_rows != state_start + point_index) {
                std::cerr << "FAIL vitality/concentration reference curve row order "
                          << vc_rows << "\n";
                return 1;
            }
            std::uint32_t expected_x_bits = 0, expected_y_bits = 0;
            try {
                std::size_t x_used = 0, y_used = 0;
                if (x_hex.size() != 8 || y_hex.size() != 8) {
                    throw std::invalid_argument("hex width");
                }
                expected_x_bits = static_cast<std::uint32_t>(std::stoul(x_hex, &x_used, 16));
                expected_y_bits = static_cast<std::uint32_t>(std::stoul(y_hex, &y_used, 16));
                if (x_used != 8 || y_used != 8) {
                    throw std::invalid_argument("hex suffix");
                }
            } catch (...) {
                std::cerr << "FAIL malformed vitality/concentration reference curve hex row "
                          << vc_rows << "\n";
                return 1;
            }
            const auto actual = panel_token == "Vitality"
                ? d::vitality_reference_point(v_state, point_index)
                : d::concentration_reference_point(c_state, point_index);
            const float actual_x = static_cast<float>(actual.x);
            const float actual_y = static_cast<float>(actual.y);
            std::uint32_t actual_x_bits = 0, actual_y_bits = 0;
            std::memcpy(&actual_x_bits, &actual_x, sizeof actual_x_bits);
            std::memcpy(&actual_y_bits, &actual_y, sizeof actual_y_bits);
            if (actual_x_bits != expected_x_bits || actual_y_bits != expected_y_bits) {
                std::cerr << "FAIL vitality/concentration reference curve binary32 history row "
                          << vc_rows << " got=" << std::hex << actual_x_bits << "," << actual_y_bits
                          << " expected=" << expected_x_bits << "," << expected_y_bits
                          << std::dec << "\n";
                return 1;
            }
            checks += 2;
            char actual_x_text[64], actual_y_text[64];
            std::snprintf(actual_x_text, sizeof actual_x_text,
                          panel_token == "Vitality" ? "%.2f" : "%.0f", actual.x);
            std::snprintf(actual_y_text, sizeof actual_y_text, "%.6f", actual.y);
            if (std::string(actual_x_text) != native_x || std::string(actual_y_text) != native_y) {
                std::cerr << "FAIL vitality/concentration reference curve text history row "
                          << vc_rows << " got=" << actual_x_text << "," << actual_y_text
                          << " native=" << native_x << "," << native_y << "\n";
                return 1;
            }
            checks += 2;
            if (panel_token == "Vitality") {
                ++vitality_reference_matches;
                ++vitality_reference_rows;
            } else {
                ++concentration_reference_matches;
                ++concentration_reference_rows;
            }
            ++vc_rows;
        }
        if (vitality_reference_rows != 63 || concentration_reference_rows != 103 ||
            vitality_reference_matches != vitality_reference_rows ||
            concentration_reference_matches != concentration_reference_rows) {
            std::cerr << "unexpected vitality/concentration reference curve history counts\n";
            return 1;
        }
    }
    if (argc >= 18) {
        std::ifstream source_input(argv[17]);
        if (!source_input) {
            std::cerr << "cannot open emotional variation source boundaries: " << argv[17] << "\n";
            return 66;
        }
        std::string source_header;
        if (!std::getline(source_input, source_header) ||
            source_header != "raw_f64_hex\tstored_f32_hex\texpected_state\texpected_display") {
            std::cerr << "FAIL emotional variation source boundary header\n";
            return 1;
        }
        while (std::getline(source_input, line)) {
            std::istringstream row_stream(line);
            std::string raw_hex, stored_hex, state_token, expected_display, extra;
            if (!(row_stream >> raw_hex >> stored_hex >> state_token >> expected_display) ||
                (row_stream >> extra)) {
                std::cerr << "FAIL malformed emotional variation source boundary row "
                          << emotional_source_rows << "\n";
                return 1;
            }
            if (raw_hex.size() != 16 || stored_hex.size() != 8) {
                std::cerr << "FAIL emotional variation source boundary hex width row "
                          << emotional_source_rows << "\n";
                return 1;
            }
            std::uint64_t raw_bits = 0;
            std::uint32_t expected_stored_bits = 0;
            try {
                std::size_t raw_used = 0, stored_used = 0;
                raw_bits = std::stoull(raw_hex, &raw_used, 16);
                expected_stored_bits = static_cast<std::uint32_t>(
                    std::stoul(stored_hex, &stored_used, 16));
                if (raw_used != 16 || stored_used != 8 ||
                    raw_hex.find_first_of("+-") != std::string::npos ||
                    stored_hex.find_first_of("+-") != std::string::npos) {
                    throw std::invalid_argument("hex spelling");
                }
            } catch (...) {
                std::cerr << "FAIL emotional variation source boundary hex row "
                          << emotional_source_rows << "\n";
                return 1;
            }
            d::EmotionalVariationState expected_state = d::EmotionalVariationState::Unknown;
            if (state_token == "very_low") expected_state = d::EmotionalVariationState::VeryLow;
            else if (state_token == "very_stable") expected_state = d::EmotionalVariationState::VeryStable;
            else if (state_token == "stable") expected_state = d::EmotionalVariationState::Stable;
            else if (state_token == "unstable") expected_state = d::EmotionalVariationState::Unstable;
            else if (state_token == "very_unstable") expected_state = d::EmotionalVariationState::VeryUnstable;
            else if (state_token == "unknown") expected_state = d::EmotionalVariationState::Unknown;
            else {
                std::cerr << "FAIL emotional variation source boundary state token row "
                          << emotional_source_rows << "\n";
                return 1;
            }
            double raw = 0.0;
            std::memcpy(&raw, &raw_bits, sizeof raw);
            float stored = 0.0f;
            std::memcpy(&stored, &expected_stored_bits, sizeof stored);
            const double displayed = d::emotional_variation_display(raw);
            const float actual_stored = static_cast<float>(raw);
            std::uint32_t actual_stored_bits = 0;
            std::memcpy(&actual_stored_bits, &actual_stored, sizeof actual_stored_bits);
            if (actual_stored_bits != expected_stored_bits) {
                std::cerr << "FAIL emotional variation source boundary binary32 row "
                          << emotional_source_rows << " got=" << std::hex << actual_stored_bits
                          << " expected=" << expected_stored_bits << std::dec << "\n";
                return 1;
            }
            ++checks;
            char actual_display[64];
            std::snprintf(actual_display, sizeof actual_display, "%.1f", displayed);
            if (std::string(actual_display) != expected_display) {
                std::cerr << "FAIL emotional variation source boundary display row "
                          << emotional_source_rows << " got=" << actual_display
                          << " expected=" << expected_display << "\n";
                return 1;
            }
            ++checks;
            if (d::emotional_variation_state(raw) != expected_state ||
                d::emotional_variation_state(static_cast<double>(stored)) != expected_state) {
                std::cerr << "FAIL emotional variation source boundary state row "
                          << emotional_source_rows << " token=" << state_token << "\n";
                return 1;
            }
            checks += 2;
            ++emotional_source_matches;
            ++emotional_source_rows;
        }
        if (emotional_source_rows != 33 || emotional_source_matches != 33) {
            std::cerr << "unexpected emotional variation source boundary counts\n";
            return 1;
        }
    }
    if (argc >= 19) {
        auto comment_text = [](d::IEChangeComment value) {
            char buffer[160];
            std::snprintf(buffer, sizeof buffer, "(%.2f,%.2f)",
                          value.first, value.second);
            return std::string(buffer);
        };
        auto both_nan = [](d::IEChangeComment value) {
            return std::isnan(value.first) && std::isnan(value.second);
        };
        const auto normal_comment = d::ie_change_comment_values(0.0383914, 0.0517608);
        if (normal_comment.first != 0.03839140012860298 ||
            normal_comment.second != 0.051760800182819366 ||
            comment_text(normal_comment) != "(0.04,0.05)") {
            std::cerr << "FAIL IE change comment widening and text\n";
            return 1;
        }
        const auto rounded_comment = d::ie_change_comment_values(0.005, 0.994999999);
        if (rounded_comment.first != 0.004999999888241291 ||
            rounded_comment.second != 0.9950000047683716 ||
            comment_text(rounded_comment) != "(0.00,1.00)") {
            std::cerr << "FAIL IE change comment binary32 before formatting\n";
            return 1;
        }
        const auto negative_zero_comment =
            d::ie_change_comment_values(-0.0, -0.375);
        if (!std::signbit(negative_zero_comment.first) ||
            negative_zero_comment.second != -0.375 ||
            comment_text(negative_zero_comment) != "(-0.00,-0.38)") {
            std::cerr << "FAIL IE change comment negative zero and tie\n";
            return 1;
        }
        const auto positive_tie_comment =
            d::ie_change_comment_values(0.125, 0.375);
        if (positive_tie_comment.first != 0.125 ||
            positive_tie_comment.second != 0.375 ||
            comment_text(positive_tie_comment) != "(0.12,0.38)") {
            std::cerr << "FAIL IE change comment positive ties\n";
            return 1;
        }
        const auto tiny_comment = d::ie_change_comment_values(1e-45, -1e-45);
        if (tiny_comment.first != 1.401298464324817e-45 ||
            tiny_comment.second != -1.401298464324817e-45 ||
            comment_text(tiny_comment) != "(0.00,-0.00)") {
            std::cerr << "FAIL IE change comment subnormal fields\n";
            return 1;
        }
        const auto largest_comment =
            d::ie_change_comment_values(3.4028234663852886e+38, 0.0);
        if (largest_comment.first != 3.4028234663852886e+38 ||
            comment_text(largest_comment) !=
                "(340282346638528859811704183484516925440.00,0.00)") {
            std::cerr << "FAIL IE change comment largest finite field\n";
            return 1;
        }
        const double bad_comment_inputs[] = {
            std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),
            1e39,
        };
        for (double bad : bad_comment_inputs) {
            if (!both_nan(d::ie_change_comment_values(bad, 0.5)) ||
                !both_nan(d::ie_change_comment_values(0.5, bad))) {
                std::cerr << "FAIL IE change comment invalid field handling\n";
                return 1;
            }
        }
        checks += 12;

        std::ifstream source_input(argv[18]);
        if (!source_input) {
            std::cerr << "cannot open IE change comment history: " << argv[18] << "\n";
            return 66;
        }
        std::string source_header;
        if (!std::getline(source_input, source_header) ||
            source_header != "first_raw\tsecond_raw\tfirst_f32_hex\tsecond_f32_hex\tformatted_comment\tnative_comment\tresult_relative") {
            std::cerr << "FAIL IE change comment history header\n";
            return 1;
        }
        while (std::getline(source_input, line)) {
            std::istringstream row_stream(line);
            std::string first_raw, second_raw, first_hex, second_hex;
            std::string formatted, native, relative, extra;
            if (!(std::getline(row_stream, first_raw, '\t') &&
                  std::getline(row_stream, second_raw, '\t') &&
                  std::getline(row_stream, first_hex, '\t') &&
                  std::getline(row_stream, second_hex, '\t') &&
                  std::getline(row_stream, formatted, '\t') &&
                  std::getline(row_stream, native, '\t') &&
                  std::getline(row_stream, relative)) ||
                std::getline(row_stream, extra) || relative.empty()) {
                std::cerr << "FAIL malformed IE change comment history row "
                          << ie_comment_rows << "\n";
                return 1;
            }
            double first = 0.0, second = 0.0;
            std::uint32_t expected_first_bits = 0, expected_second_bits = 0;
            try {
                if (first_hex.size() != 8 || second_hex.size() != 8 ||
                    first_hex.find_first_of("+-") != std::string::npos ||
                    second_hex.find_first_of("+-") != std::string::npos) {
                    throw std::invalid_argument("binary32 hex spelling");
                }
                std::size_t first_used = 0, second_used = 0;
                first = std::stod(first_raw, &first_used);
                second = std::stod(second_raw, &second_used);
                if (first_used != first_raw.size() ||
                    second_used != second_raw.size() ||
                    !std::isfinite(first) || !std::isfinite(second)) {
                    throw std::invalid_argument("raw finite values");
                }
                expected_first_bits = static_cast<std::uint32_t>(
                    std::stoul(first_hex, nullptr, 16));
                expected_second_bits = static_cast<std::uint32_t>(
                    std::stoul(second_hex, nullptr, 16));
            } catch (...) {
                std::cerr << "FAIL IE change comment history row values "
                          << ie_comment_rows << "\n";
                return 1;
            }
            const auto actual = d::ie_change_comment_values(first, second);
            const float actual_first = static_cast<float>(actual.first);
            const float actual_second = static_cast<float>(actual.second);
            std::uint32_t actual_first_bits = 0, actual_second_bits = 0;
            std::memcpy(&actual_first_bits, &actual_first, sizeof actual_first_bits);
            std::memcpy(&actual_second_bits, &actual_second, sizeof actual_second_bits);
            if (actual_first_bits != expected_first_bits ||
                actual_second_bits != expected_second_bits) {
                std::cerr << "FAIL IE change comment history bits row "
                          << ie_comment_rows << " got=" << std::hex
                          << actual_first_bits << ","
                          << actual_second_bits << " expected="
                          << expected_first_bits << "," << expected_second_bits
                          << std::dec << "\n";
                return 1;
            }
            checks += 2;
            char actual_text[160];
            std::snprintf(actual_text, sizeof actual_text, "(%.2f,%.2f)",
                          actual.first, actual.second);
            if (std::string(actual_text) != formatted ||
                std::string(actual_text) != native) {
                std::cerr << "FAIL IE change comment history text row "
                          << ie_comment_rows << " got=" << actual_text
                          << " formatted=" << formatted << " native=" << native
                          << " source=" << relative << "\n";
                return 1;
            }
            checks += 2;
            ++ie_comment_matches;
            ++ie_comment_rows;
        }
        if (ie_comment_rows != 1896 || ie_comment_matches != ie_comment_rows) {
            std::cerr << "unexpected IE change comment history counts\n";
            return 1;
        }
    }
    if (argc >= 20) {
        const auto format_point = [](d::IEChangeCurvePoint value) {
            char time[192], energy[192], information[192];
            std::snprintf(time, sizeof time, "%.6f", value.time_x);
            std::snprintf(energy, sizeof energy, "%.6f", value.energy_y);
            std::snprintf(information, sizeof information, "%.6f",
                          value.information_y);
            return std::array<std::string, 3>{time, energy, information};
        };
        const auto all_nan = [](d::IEChangeCurvePoint value) {
            return std::isnan(value.time_x) && std::isnan(value.energy_y) &&
                   std::isnan(value.information_y);
        };
        const auto representative =
            d::ie_change_curve_point(59.5941, 0.518161, 0.291621);
        if (representative.time_x != 59.59410095214844 ||
            representative.energy_y != 2.9162099957466125 ||
            representative.information_y != 51.816099882125854 ||
            format_point(representative) !=
                std::array<std::string, 3>{"59.594101", "2.916210",
                                            "51.816100"}) {
            std::cerr << "FAIL IE change curve widening and text\n";
            return 1;
        }
        const auto signed_tiny =
            d::ie_change_curve_point(0.0, 1.401298464324817e-45, -0.0);
        if (signed_tiny.time_x != 0.0 || !std::signbit(signed_tiny.energy_y) ||
            signed_tiny.information_y != 1.401298464324817e-43 ||
            format_point(signed_tiny) !=
                std::array<std::string, 3>{"0.000000", "-0.000000",
                                            "0.000000"}) {
            std::cerr << "FAIL IE change curve signed zero or subnormal\n";
            return 1;
        }
        const double largest_narrow =
            static_cast<double>(std::numeric_limits<float>::max());
        const auto largest_frame =
            d::ie_change_curve_point(largest_narrow, largest_narrow, -0.0);
        if (largest_frame.time_x != largest_narrow ||
            largest_frame.energy_y != -0.0 ||
            largest_frame.information_y != largest_narrow * 100.0 ||
            !std::signbit(largest_frame.energy_y)) {
            std::cerr << "FAIL IE change curve largest float fields\n";
            return 1;
        }
        const double bad_curve_inputs[] = {
            std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),
            3.5e38,
        };
        for (double bad : bad_curve_inputs) {
            if (!all_nan(d::ie_change_curve_point(bad, 0.5, 0.25)) ||
                !all_nan(d::ie_change_curve_point(0.5, bad, 0.25)) ||
                !all_nan(d::ie_change_curve_point(0.5, 0.25, bad))) {
                std::cerr << "FAIL IE change curve invalid input handling\n";
                return 1;
            }
            checks += 3;
        }
        checks += 1;

        std::ifstream curve_input(argv[19]);
        if (!curve_input) {
            std::cerr << "cannot open IE change curve history: " << argv[19]
                      << "\n";
            return 66;
        }
        std::string curve_header;
        if (!std::getline(curve_input, curve_header) ||
            curve_header !=
                "dt1_raw\tinformation_i1_raw\tenergy_e1_raw\ttime_x_hex\tenergy_y_hex\tinformation_y_hex\ttime_x_text\tenergy_y_text\tinformation_y_text\tnative_x_e\tnative_energy_y\tnative_x_i\tnative_information_y") {
            std::cerr << "FAIL IE change curve history header\n";
            return 1;
        }
        while (std::getline(curve_input, line)) {
            std::istringstream row_stream(line);
            std::string dt_text, i1_text, e1_text, time_hex, energy_hex;
            std::string information_hex, model_time, model_energy, model_info;
            std::string native_x_e, native_energy, native_x_i, native_info;
            std::string extra;
            if (!(std::getline(row_stream, dt_text, '\t') &&
                  std::getline(row_stream, i1_text, '\t') &&
                  std::getline(row_stream, e1_text, '\t') &&
                  std::getline(row_stream, time_hex, '\t') &&
                  std::getline(row_stream, energy_hex, '\t') &&
                  std::getline(row_stream, information_hex, '\t') &&
                  std::getline(row_stream, model_time, '\t') &&
                  std::getline(row_stream, model_energy, '\t') &&
                  std::getline(row_stream, model_info, '\t') &&
                  std::getline(row_stream, native_x_e, '\t') &&
                  std::getline(row_stream, native_energy, '\t') &&
                  std::getline(row_stream, native_x_i, '\t') &&
                  std::getline(row_stream, native_info)) ||
                std::getline(row_stream, extra) || native_x_e.empty() ||
                native_x_i.empty()) {
                std::cerr << "FAIL malformed IE change curve history frame "
                          << ie_curve_frames << "\n";
                return 1;
            }
            double dt = 0.0, information = 0.0, energy = 0.0;
            std::uint64_t expected_time = 0, expected_energy = 0,
                          expected_information = 0;
            try {
                std::size_t dt_used = 0, info_used = 0, energy_used = 0;
                dt = std::stod(dt_text, &dt_used);
                information = std::stod(i1_text, &info_used);
                energy = std::stod(e1_text, &energy_used);
                if (dt_used != dt_text.size() ||
                    info_used != i1_text.size() ||
                    energy_used != e1_text.size() || !std::isfinite(dt) ||
                    !std::isfinite(information) || !std::isfinite(energy) ||
                    time_hex.size() != 16 || energy_hex.size() != 16 ||
                    information_hex.size() != 16 ||
                    time_hex.find_first_of("+-") != std::string::npos ||
                    energy_hex.find_first_of("+-") != std::string::npos ||
                    information_hex.find_first_of("+-") != std::string::npos) {
                    throw std::invalid_argument("IE curve frame input/hex");
                }
                expected_time = std::stoull(time_hex, nullptr, 16);
                expected_energy = std::stoull(energy_hex, nullptr, 16);
                expected_information =
                    std::stoull(information_hex, nullptr, 16);
            } catch (...) {
                std::cerr << "FAIL IE change curve history frame values "
                          << ie_curve_frames << "\n";
                return 1;
            }
            const auto actual =
                d::ie_change_curve_point(dt, information, energy);
            std::uint64_t actual_time = 0, actual_energy = 0,
                          actual_information = 0;
            std::memcpy(&actual_time, &actual.time_x, sizeof actual_time);
            std::memcpy(&actual_energy, &actual.energy_y,
                        sizeof actual_energy);
            std::memcpy(&actual_information, &actual.information_y,
                        sizeof actual_information);
            if (actual_time != expected_time ||
                actual_energy != expected_energy ||
                actual_information != expected_information) {
                std::cerr << "FAIL IE change curve history bits frame "
                          << ie_curve_frames << " got=" << std::hex
                          << actual_time << "," << actual_energy << ","
                          << actual_information << " expected=" << expected_time
                          << "," << expected_energy << ","
                          << expected_information << std::dec << "\n";
                return 1;
            }
            checks += 3;
            const auto formatted = format_point(actual);
            if (formatted != std::array<std::string, 3>{
                                 model_time, model_energy, model_info}) {
                std::cerr << "FAIL IE change curve history text frame "
                          << ie_curve_frames << " got=" << formatted[0] << ","
                          << formatted[1] << "," << formatted[2] << "\n";
                return 1;
            }
            checks += 3;
            if (formatted[0] != native_x_e ||
                formatted[0] != native_x_i ||
                formatted[1] != native_energy ||
                formatted[2] != native_info) {
                std::cerr << "FAIL IE change curve native text frame "
                          << ie_curve_frames << " got=" << formatted[0] << ","
                          << formatted[1] << "," << formatted[2] << "\n";
                return 1;
            }
            checks += 4;
            ie_curve_coordinates += 4;
            ++ie_curve_matches;
            ++ie_curve_frames;
        }
        if (ie_curve_frames != 189867 ||
            ie_curve_matches != ie_curve_frames ||
            ie_curve_coordinates != 759468) {
            std::cerr << "unexpected IE change curve history counts\n";
            return 1;
        }
    }
    if (argc >= 21) {
        using d::BrainFatigueSeriesDisplay;
        using d::IEChangeSummary;
        const auto double_bits = [](double value) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        };
        const auto float_bits = [](double value) {
            const float narrowed = static_cast<float>(value);
            std::uint32_t bits = 0;
            std::memcpy(&bits, &narrowed, sizeof(bits));
            return bits;
        };
        const auto one_decimal = [](double value) {
            char buffer[128];
            const int used = std::snprintf(buffer, sizeof(buffer), "%.1f", value);
            return used > 0 && static_cast<std::size_t>(used) < sizeof(buffer)
                       ? std::string(buffer)
                       : std::string();
        };
        const auto tab_cells = [](const std::string& record) {
            std::vector<std::string> cells;
            std::size_t begin = 0;
            while (true) {
                const std::size_t end = record.find('\t', begin);
                cells.push_back(record.substr(begin, end == std::string::npos
                                                         ? std::string::npos
                                                         : end - begin));
                if (end == std::string::npos) break;
                begin = end + 1;
            }
            return cells;
        };
        const double info_frames[2] = {0.34278085003499786, 0.8002191181320167};
        const double energy_frames[2] = {0.13175690683712737, 1.018243028190339};
        const IEChangeSummary summary = d::ie_change_summary(info_frames, energy_frames, 2);
        const BrainFatigueSeriesDisplay info_shown =
            d::brain_fatigue_series_display(summary.information.mean, summary.information.mean);
        const BrainFatigueSeriesDisplay energy_shown =
            d::brain_fatigue_series_display(summary.energy.mean, summary.energy.mean);
        if (float_bits(summary.information.mean) != 0x4264999aU ||
            double_bits(info_shown.information) != 0x404c99999999999aULL ||
            one_decimal(info_shown.information) != "57.2" ||
            one_decimal((info_frames[0] + info_frames[1]) * 50.0) != "57.1") {
            std::cerr << "FAIL fatigue series information binary32 distinguisher\n";
            return 1;
        }
        checks += 4;
        if (float_bits(summary.energy.mean) != 0x40b80000U ||
            double_bits(energy_shown.energy) != 0x4017333333333333ULL ||
            one_decimal(energy_shown.energy) != "5.8" ||
            one_decimal((energy_frames[0] + energy_frames[1]) * 5.0) != "5.7") {
            std::cerr << "FAIL fatigue series energy binary32 distinguisher\n";
            return 1;
        }
        checks += 4;
        const double ties[4] = {12.25, -12.25, 12.75, -12.75};
        const std::uint64_t tie_bits[4] = {
            0x4028666666666666ULL, 0xc028666666666666ULL,
            0x402999999999999aULL, 0xc02999999999999aULL};
        for (std::size_t i = 0; i < 4; ++i) {
            const BrainFatigueSeriesDisplay shown = d::brain_fatigue_series_display(ties[i], ties[i]);
            if (double_bits(shown.information) != tie_bits[i] ||
                double_bits(shown.energy) != tie_bits[i] ||
                std::signbit(shown.information) != std::signbit(ties[i]) ||
                std::signbit(shown.energy) != std::signbit(ties[i])) {
                std::cerr << "FAIL fatigue series ties-to-even case " << i << "\n";
                return 1;
            }
            checks += 1;
        }
        const BrainFatigueSeriesDisplay signed_zero = d::brain_fatigue_series_display(-0.0, 0.0);
        if (double_bits(signed_zero.information) != 0x8000000000000000ULL ||
            double_bits(signed_zero.energy) != 0 ||
            one_decimal(signed_zero.information) != "-0.0" ||
            one_decimal(signed_zero.energy) != "0.0") {
            std::cerr << "FAIL fatigue series signed zero\n";
            return 1;
        }
        checks += 2;
        const double tiny = std::numeric_limits<float>::denorm_min();
        const BrainFatigueSeriesDisplay underflow = d::brain_fatigue_series_display(-tiny, tiny);
        if (double_bits(underflow.information) != 0x8000000000000000ULL ||
            double_bits(underflow.energy) != 0 ||
            one_decimal(underflow.information) != "-0.0" ||
            one_decimal(underflow.energy) != "0.0") {
            std::cerr << "FAIL fatigue series subnormal rounding sign\n";
            return 1;
        }
        checks += 2;
        const double max_f32 = static_cast<double>(std::numeric_limits<float>::max());
        const BrainFatigueSeriesDisplay largest = d::brain_fatigue_series_display(max_f32, max_f32);
        if (double_bits(largest.information) != 0x47efffffe0000000ULL ||
            double_bits(largest.energy) != 0x47efffffe0000000ULL) {
            std::cerr << "FAIL fatigue series widened binary32 maximum\n";
            return 1;
        }
        checks += 1;
        const BrainFatigueSeriesDisplay mixed_nan =
            d::brain_fatigue_series_display(std::numeric_limits<double>::quiet_NaN(),
                                            std::numeric_limits<double>::infinity());
        const BrainFatigueSeriesDisplay mixed_inf =
            d::brain_fatigue_series_display(-std::numeric_limits<double>::infinity(),
                                            std::numeric_limits<double>::quiet_NaN());
        if (!std::isnan(mixed_nan.information) || !std::isinf(mixed_nan.energy) ||
            mixed_nan.energy < 0.0 || !std::isinf(mixed_inf.information) ||
            mixed_inf.information > 0.0 || !std::isnan(mixed_inf.energy)) {
            std::cerr << "FAIL fatigue series non-finite propagation\n";
            return 1;
        }
        checks += 2;

        std::ifstream series_input(argv[20]);
        if (!series_input) {
            std::cerr << "cannot open BrainFatigue series vectors: " << argv[20] << "\n";
            return 66;
        }
        std::string series_line;
        if (!std::getline(series_input, series_line) ||
            series_line !=
                "information_stored_hex\tenergy_stored_hex\tinformation_display_hex\t"
                "energy_display_hex\tinformation_display\tenergy_display\t"
                "native_information\tnative_energy\tresult_relative" ||
            series_line.find('\r') != std::string::npos) {
            std::cerr << "FAIL BrainFatigue series vector header\n";
            return 1;
        }
        const auto parse_hex_bits = [](const std::string& cell, std::size_t width,
                                       std::uint64_t& value) {
            if (cell.size() != width ||
                cell.find_first_not_of("0123456789abcdef") != std::string::npos) {
                return false;
            }
            try {
                std::size_t used = 0;
                value = std::stoull(cell, &used, 16);
                return used == cell.size();
            } catch (...) {
                return false;
            }
        };
        while (std::getline(series_input, series_line)) {
            if (!series_line.empty() && series_line.back() == '\r') series_line.pop_back();
            if (series_line.empty()) continue;
            const auto cells = tab_cells(series_line);
            if (cells.size() != 9) {
                std::cerr << "FAIL BrainFatigue series vector width row " << brain_series_rows << "\n";
                return 1;
            }
            std::uint64_t info_bits = 0, energy_bits = 0, expected_info_bits = 0, expected_energy_bits = 0;
            if (!parse_hex_bits(cells[0], 8, info_bits) ||
                !parse_hex_bits(cells[1], 8, energy_bits) ||
                !parse_hex_bits(cells[2], 16, expected_info_bits) ||
                !parse_hex_bits(cells[3], 16, expected_energy_bits)) {
                std::cerr << "FAIL BrainFatigue series binary hex row " << brain_series_rows << "\n";
                return 1;
            }
            if (cells[8].empty()) {
                std::cerr << "FAIL BrainFatigue series missing result identity row " << brain_series_rows << "\n";
                return 1;
            }
            const std::uint32_t info32 = static_cast<std::uint32_t>(info_bits);
            const std::uint32_t energy32 = static_cast<std::uint32_t>(energy_bits);
            float info_stored = 0.0f, energy_stored = 0.0f;
            std::memcpy(&info_stored, &info32, sizeof(info32));
            std::memcpy(&energy_stored, &energy32, sizeof(energy32));
            const BrainFatigueSeriesDisplay shown = d::brain_fatigue_series_display(
                static_cast<double>(info_stored), static_cast<double>(energy_stored));
            if (!std::isfinite(shown.information) || !std::isfinite(shown.energy) ||
                double_bits(shown.information) != expected_info_bits ||
                double_bits(shown.energy) != expected_energy_bits) {
                std::cerr << "FAIL BrainFatigue series returned double bits row "
                          << brain_series_rows << "\n";
                return 1;
            }
            checks += 2;
            const std::string model_info = one_decimal(shown.information);
            const std::string model_energy = one_decimal(shown.energy);
            if (model_info != cells[4] || model_energy != cells[5]) {
                std::cerr << "FAIL BrainFatigue series model text row " << brain_series_rows << "\n";
                return 1;
            }
            checks += 2;
            if (model_info != cells[6] || model_energy != cells[7]) {
                std::cerr << "FAIL BrainFatigue series native text row " << brain_series_rows << "\n";
                return 1;
            }
            checks += 2;
            ++brain_series_matches;
            ++brain_series_rows;
            brain_series_fields += 2;
        }
        if (brain_series_rows != 1896 || brain_series_matches != brain_series_rows ||
            brain_series_fields != 3792) {
            std::cerr << "unexpected BrainFatigue series history counts\n";
            return 1;
        }
    }
    if (argc >= 22) {
        const auto two_decimals = [](double value) {
            char buffer[128];
            const int used = std::snprintf(buffer, sizeof(buffer), "%.2f", value);
            return used > 0 && static_cast<std::size_t>(used) < sizeof(buffer)
                       ? std::string(buffer)
                       : std::string();
        };
        const auto bits_of_double = [](double value) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        };
        const double rounded_cases[] = {
            0.005, 0.015, 0.025, 0.035, 0.045, 0.055, 0.075,
            -0.005, -0.015, -0.045,
            0.125, 0.375, 0.625, 0.875,
            -0.125, -0.375, -0.625, -0.875,
            -0.004, -0.0051,
        };
        const char* const rounded_text[] = {
            "0.00", "0.01", "0.03", "0.04", "0.05", "0.05", "0.08",
            "-0.00", "-0.01", "-0.05",
            "0.12", "0.38", "0.62", "0.88",
            "-0.12", "-0.38", "-0.62", "-0.88",
            "-0.00", "-0.01",
        };
        static_assert(sizeof(rounded_cases) / sizeof(rounded_cases[0]) ==
                      sizeof(rounded_text) / sizeof(rounded_text[0]),
                      "brain fatigue display vector count");
        for (std::size_t i = 0; i < sizeof(rounded_cases) / sizeof(rounded_cases[0]); ++i) {
            const double shown = d::brain_fatigue_level_display(rounded_cases[i]);
            if (!std::isfinite(shown) || two_decimals(shown) != rounded_text[i]) {
                std::cerr << "FAIL brain fatigue level display vector " << i
                          << " got=" << two_decimals(shown)
                          << " expected=" << rounded_text[i] << "\n";
                return 1;
            }
            ++checks;
        }
        const double positive_zero = d::brain_fatigue_level_display(0.0);
        const double negative_zero = d::brain_fatigue_level_display(-0.0);
        const double tiny = std::numeric_limits<float>::denorm_min();
        const double positive_underflow = d::brain_fatigue_level_display(static_cast<double>(tiny));
        const double negative_underflow = d::brain_fatigue_level_display(-static_cast<double>(tiny));
        if (bits_of_double(positive_zero) != 0u ||
            bits_of_double(negative_zero) != 0x8000000000000000ULL ||
            two_decimals(negative_zero) != "-0.00" ||
            bits_of_double(positive_underflow) != 0u ||
            bits_of_double(negative_underflow) != 0x8000000000000000ULL ||
            two_decimals(negative_underflow) != "-0.00") {
            std::cerr << "FAIL brain fatigue level display signed zero or underflow\n";
            return 1;
        }
        checks += 2;
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double positive_inf = std::numeric_limits<double>::infinity();
        const double negative_inf = -positive_inf;
        if (!std::isnan(d::brain_fatigue_level_display(nan)) ||
            d::brain_fatigue_level_display(positive_inf) != positive_inf ||
            d::brain_fatigue_level_display(negative_inf) != negative_inf ||
            d::brain_fatigue_level_display(1e300) != positive_inf ||
            d::brain_fatigue_level_display(-1e300) != negative_inf) {
            std::cerr << "FAIL brain fatigue level display non-finite propagation\n";
            return 1;
        }
        checks += 2;
        const std::array<double, 5> stored_cases = {
            0.125, 0.375, -0.125, -0.375, -0.0,
        };
        for (const double stored_input : stored_cases) {
            const float stored_float = static_cast<float>(stored_input);
            const double widened = static_cast<double>(stored_float);
            const double via_stored = d::brain_fatigue_level_display(widened);
            const double via_raw = d::brain_fatigue_level_display(stored_input);
            if (bits_of_double(via_stored) != bits_of_double(via_raw) ||
                two_decimals(via_stored) != two_decimals(via_raw)) {
                std::cerr << "FAIL brain fatigue level display binary32 widening\n";
                return 1;
            }
            ++checks;
        }

        std::ifstream level_input(argv[21]);
        if (!level_input) {
            std::cerr << "cannot open BrainFatigue level display vectors: "
                      << argv[21] << "\n";
            return 66;
        }
        std::string level_line;
        if (!std::getline(level_input, level_line) ||
            level_line != "stored_f32_hex\trounded_level_text\tnative_level_text\tresult_relative" ||
            level_line.find('\r') != std::string::npos) {
            std::cerr << "FAIL BrainFatigue level display vector header\n";
            return 1;
        }
        while (std::getline(level_input, level_line)) {
            if (!level_line.empty() && level_line.back() == '\r') level_line.pop_back();
            if (level_line.empty()) continue;
            std::vector<std::string> cells;
            std::size_t begin = 0;
            while (true) {
                const std::size_t end = level_line.find('\t', begin);
                cells.push_back(level_line.substr(begin, end == std::string::npos
                                                          ? std::string::npos
                                                          : end - begin));
                if (end == std::string::npos) break;
                begin = end + 1;
            }
            if (cells.size() != 4 || cells[3].empty()) {
                std::cerr << "FAIL BrainFatigue level display vector width row "
                          << brain_level_display_rows << "\n";
                return 1;
            }
            const std::string& hex = cells[0];
            if (hex.size() != 8 ||
                hex.find_first_not_of("0123456789abcdef") != std::string::npos) {
                std::cerr << "FAIL BrainFatigue level display binary hex row "
                          << brain_level_display_rows << "\n";
                return 1;
            }
            std::uint32_t bits = 0;
            try {
                std::size_t used = 0;
                const unsigned long parsed = std::stoul(hex, &used, 16);
                if (used != hex.size() || parsed > std::numeric_limits<std::uint32_t>::max()) {
                    std::cerr << "FAIL BrainFatigue level display hex range row "
                              << brain_level_display_rows << "\n";
                    return 1;
                }
                bits = static_cast<std::uint32_t>(parsed);
            } catch (...) {
                std::cerr << "FAIL BrainFatigue level display hex parse row "
                          << brain_level_display_rows << "\n";
                return 1;
            }
            float stored = 0.0f;
            std::memcpy(&stored, &bits, sizeof(stored));
            const double shown = d::brain_fatigue_level_display(static_cast<double>(stored));
            const std::string formatted = two_decimals(shown);
            if (!std::isfinite(shown) ||
                formatted != cells[1] ||
                formatted != cells[2]) {
                std::cerr << "FAIL BrainFatigue level display row "
                          << brain_level_display_rows << " stored=" << hex
                          << " got=" << formatted
                          << " expected=" << cells[1]
                          << " native=" << cells[2] << "\n";
                return 1;
            }
            checks += 2;
            ++brain_level_display_matches;
            ++brain_level_display_rows;
        }
        if (brain_level_display_rows != 1896 ||
            brain_level_display_matches != brain_level_display_rows) {
            std::cerr << "unexpected BrainFatigue level display history counts\n";
            return 1;
        }
    }
    if (argc >= 23) {
        using d::IECorrelationCurvePoint;
        const auto double_bits = [](double value) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        };
        const auto format_six = [](const IECorrelationCurvePoint& point) {
            char x_buffer[128], y_buffer[128];
            const int x_used = std::snprintf(x_buffer, sizeof(x_buffer), "%.6f",
                                             point.time_x);
            const int y_used = std::snprintf(y_buffer, sizeof(y_buffer), "%.6f",
                                             point.correlation_y);
            return std::array<std::string, 2>{
                x_used > 0 && static_cast<std::size_t>(x_used) < sizeof(x_buffer)
                    ? std::string(x_buffer) : std::string(),
                y_used > 0 && static_cast<std::size_t>(y_used) < sizeof(y_buffer)
                    ? std::string(y_buffer) : std::string()};
        };
        const IECorrelationCurvePoint representative =
            d::ie_correlation_curve_point(59.5941, 0.518161, 0.291621);
        if (double_bits(representative.time_x) != 0x404dcc0b80000000ULL ||
            double_bits(representative.correlation_y) != 0x4031c4af80000000ULL ||
            format_six(representative) !=
                std::array<std::string, 2>{"59.594101", "17.768303"}) {
            std::cerr << "FAIL IE correlation curve representative rounding\n";
            return 1;
        }
        checks += 3;
        const IECorrelationCurvePoint distinguisher =
            d::ie_correlation_curve_point(59.5941, 0.540081, 0.27063);
        if (double_bits(distinguisher.correlation_y) != 0x4033f4d900000000ULL ||
            format_six(distinguisher)[1] != "19.956436" ||
            format_six(distinguisher)[1] == "19.956434") {
            std::cerr << "FAIL IE correlation curve operand binary32 distinguisher\n";
            return 1;
        }
        checks += 3;
        const double tiny = static_cast<double>(
            std::numeric_limits<float>::denorm_min());
        const double maximum = static_cast<double>(
            std::numeric_limits<float>::max());
        const IECorrelationCurvePoint subnormal =
            d::ie_correlation_curve_point(tiny, tiny, tiny);
        if (double_bits(subnormal.time_x) != 0x36a0000000000000ULL ||
            double_bits(subnormal.correlation_y) != 0x4024000000000000ULL ||
            format_six(subnormal) !=
                std::array<std::string, 2>{"0.000000", "10.000000"}) {
            std::cerr << "FAIL IE correlation curve subnormal field\n";
            return 1;
        }
        checks += 3;
        const IECorrelationCurvePoint negative_zero =
            d::ie_correlation_curve_point(-0.0, -0.0, maximum);
        if (double_bits(negative_zero.time_x) != 0x8000000000000000ULL ||
            double_bits(negative_zero.correlation_y) != 0x8000000000000000ULL ||
            format_six(negative_zero) !=
                std::array<std::string, 2>{"-0.000000", "-0.000000"}) {
            std::cerr << "FAIL IE correlation curve signed zero\n";
            return 1;
        }
        checks += 3;
        const IECorrelationCurvePoint negative_ratio =
            d::ie_correlation_curve_point(-0.0, -0.1, 0.3);
        if (double_bits(negative_ratio.time_x) != 0x8000000000000000ULL ||
            double_bits(negative_ratio.correlation_y) != 0xc00aaaaaa0000000ULL ||
            format_six(negative_ratio) !=
                std::array<std::string, 2>{"-0.000000", "-3.333333"}) {
            std::cerr << "FAIL IE correlation curve negative ordinate\n";
            return 1;
        }
        checks += 3;
        const IECorrelationCurvePoint largest =
            d::ie_correlation_curve_point(maximum, maximum, maximum);
        if (double_bits(largest.time_x) != 0x47efffffe0000000ULL ||
            double_bits(largest.correlation_y) != 0x4024000000000000ULL ||
            format_six(largest) !=
                std::array<std::string, 2>{
                    "340282346638528859811704183484516925440.000000", "10.000000"}) {
            std::cerr << "FAIL IE correlation curve finite binary32 maximum\n";
            return 1;
        }
        checks += 3;
        const IECorrelationCurvePoint positive_infinity =
            d::ie_correlation_curve_point(0.0, 0.5, 0.0);
        if (double_bits(positive_infinity.time_x) != 0 ||
            !std::isinf(positive_infinity.correlation_y) ||
            std::signbit(positive_infinity.correlation_y) ||
            format_six(positive_infinity)[1] != "inf") {
            std::cerr << "FAIL IE correlation curve positive zero-division contract\n";
            return 1;
        }
        checks += 2;
        const IECorrelationCurvePoint zero_over_zero =
            d::ie_correlation_curve_point(0.0, 0.0, 0.0);
        if (double_bits(zero_over_zero.time_x) != 0 ||
            !std::isnan(zero_over_zero.correlation_y)) {
            std::cerr << "FAIL IE correlation curve zero-over-zero contract\n";
            return 1;
        }
        checks += 2;
        const double invalid_values[4] = {
            std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(), 3.5e38};
        for (std::size_t position = 0; position < 3; ++position) {
            for (std::size_t invalid = 0; invalid < 4; ++invalid) {
                double inputs[3] = {1.0, 0.5, 0.25};
                inputs[position] = invalid_values[invalid];
                const IECorrelationCurvePoint rejected =
                    d::ie_correlation_curve_point(inputs[0], inputs[1], inputs[2]);
                if (!std::isnan(rejected.time_x) ||
                    !std::isnan(rejected.correlation_y)) {
                    std::cerr << "FAIL IE correlation curve invalid input position "
                              << position << " kind " << invalid << "\n";
                    return 1;
                }
            }
        }
        checks += 12;
        std::ifstream correlation_input(argv[22]);
        if (!correlation_input) {
            std::cerr << "cannot open IE correlation curve vectors: " << argv[22]
                      << "\n";
            return 66;
        }
        if (!std::getline(correlation_input, line) ||
            line != "dt1_raw\tinformation_i1_raw\tenergy_e1_raw\t"
                    "time_x_hex\tcorrelation_y_hex\t"
                    "time_x_text\tcorrelation_y_text\tnative_x\tnative_y") {
            std::cerr << "unexpected IE correlation curve history header\n";
            return 1;
        }
        while (std::getline(correlation_input, line)) {
            std::istringstream row_stream(line);
            std::string dt_text, i1_text, e1_text, time_hex, correlation_hex;
            std::string model_x, model_y, native_x, native_y, extra;
            if (!(std::getline(row_stream, dt_text, '\t') &&
                  std::getline(row_stream, i1_text, '\t') &&
                  std::getline(row_stream, e1_text, '\t') &&
                  std::getline(row_stream, time_hex, '\t') &&
                  std::getline(row_stream, correlation_hex, '\t') &&
                  std::getline(row_stream, model_x, '\t') &&
                  std::getline(row_stream, model_y, '\t') &&
                  std::getline(row_stream, native_x, '\t') &&
                  std::getline(row_stream, native_y)) ||
                std::getline(row_stream, extra) || native_x.empty() ||
                native_y.empty()) {
                std::cerr << "FAIL malformed IE correlation curve history frame "
                          << ie_correlation_frames << "\n";
                return 1;
            }
            double dt = 0.0, information = 0.0, energy = 0.0;
            std::uint64_t expected_time = 0, expected_correlation = 0;
            try {
                std::size_t dt_used = 0, info_used = 0, energy_used = 0;
                dt = std::stod(dt_text, &dt_used);
                information = std::stod(i1_text, &info_used);
                energy = std::stod(e1_text, &energy_used);
                if (dt_used != dt_text.size() ||
                    info_used != i1_text.size() ||
                    energy_used != e1_text.size() || !std::isfinite(dt) ||
                    !std::isfinite(information) || !std::isfinite(energy) ||
                    time_hex.size() != 16 || correlation_hex.size() != 16 ||
                    time_hex.find_first_of("+-") != std::string::npos ||
                    correlation_hex.find_first_of("+-") != std::string::npos) {
                    throw std::invalid_argument("IE correlation frame input/hex");
                }
                expected_time = std::stoull(time_hex, nullptr, 16);
                expected_correlation =
                    std::stoull(correlation_hex, nullptr, 16);
            } catch (...) {
                std::cerr << "FAIL IE correlation curve history frame values "
                          << ie_correlation_frames << "\n";
                return 1;
            }
            const auto actual =
                d::ie_correlation_curve_point(dt, information, energy);
            if (double_bits(actual.time_x) != expected_time ||
                double_bits(actual.correlation_y) != expected_correlation) {
                std::cerr << "FAIL IE correlation curve history bits frame "
                          << ie_correlation_frames << " got=" << std::hex
                          << double_bits(actual.time_x) << ","
                          << double_bits(actual.correlation_y)
                          << " expected=" << expected_time << ","
                          << expected_correlation << std::dec << "\n";
                return 1;
            }
            checks += 2;
            const auto formatted = format_six(actual);
            if (formatted != std::array<std::string, 2>{model_x, model_y}) {
                std::cerr << "FAIL IE correlation curve history text frame "
                          << ie_correlation_frames << " got=" << formatted[0]
                          << "," << formatted[1] << "\n";
                return 1;
            }
            checks += 2;
            if (formatted[0] != native_x || formatted[1] != native_y) {
                std::cerr << "FAIL IE correlation curve native text frame "
                          << ie_correlation_frames << " got=" << formatted[0]
                          << "," << formatted[1] << " native=" << native_x
                          << "," << native_y << "\n";
                return 1;
            }
            checks += 2;
            ie_correlation_coordinates += 2;
            ++ie_correlation_matches;
            ++ie_correlation_frames;
        }
        if (ie_correlation_frames != 189867 ||
            ie_correlation_matches != ie_correlation_frames ||
            ie_correlation_coordinates != 379734) {
            std::cerr << "unexpected IE correlation curve history counts\n";
            return 1;
        }
    }
    if (argc >= 24) {
        using d::IEChangeSummary;
        using d::IEChangeSummaryDisplay;
        const auto bits_of = [](double value) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        };
        const auto format_one = [](double value) {
            char text[160];
            const int used = std::snprintf(text, sizeof(text), "%.1f", value);
            return used > 0 && static_cast<std::size_t>(used) < sizeof(text)
                ? std::string(text) : std::string();
        };
        const auto ordered = [](const IEChangeSummaryDisplay& shown) {
            return std::array<double, 6>{
                shown.energy.minimum, shown.energy.mean, shown.energy.maximum,
                shown.information.minimum, shown.information.mean,
                shown.information.maximum};
        };
        const auto check_display = [&](const char* label, const IEChangeSummary& input,
                                       const std::array<std::uint64_t, 6>& expected_bits,
                                       const std::array<std::string, 6>& expected_text) {
            const std::array<double, 6> actual =
                ordered(d::ie_change_summary_display(input));
            for (std::size_t field = 0; field < actual.size(); ++field) {
                if (bits_of(actual[field]) != expected_bits[field]) {
                    std::cerr << "FAIL IE change summary display " << label
                              << " bits field " << field << " got=" << std::hex
                              << bits_of(actual[field]) << " expected="
                              << expected_bits[field] << std::dec << "\n";
                    return false;
                }
            }
            checks += 6;
            for (std::size_t field = 0; field < actual.size(); ++field) {
                if (format_one(actual[field]) != expected_text[field]) {
                    std::cerr << "FAIL IE change summary display " << label
                              << " text field " << field << " got="
                              << format_one(actual[field]) << " expected="
                              << expected_text[field] << "\n";
                    return false;
                }
            }
            checks += 6;
            return true;
        };
        const IEChangeSummary positive_ties{
            {5.25, 12.25, 12.75}, {2.75, 100.25, 3.75}};
        if (!check_display(
                "positive ties-to-even", positive_ties,
                {0x4006666666666666ULL, 0x40590ccccccccccdULL,
                 0x400e666666666666ULL, 0x4014cccccccccccdULL,
                 0x4028666666666666ULL, 0x402999999999999aULL},
                {"2.8", "100.2", "3.8", "5.2", "12.2", "12.8"})) {
            return 1;
        }
        const IEChangeSummary negative_ties{
            {-5.25, -12.25, -12.75}, {-2.25, -100.25, -3.75}};
        if (!check_display(
                "negative ties-to-even", negative_ties,
                {0xc00199999999999aULL, 0xc0590ccccccccccdULL,
                 0xc00e666666666666ULL, 0xc014cccccccccccdULL,
                 0xc028666666666666ULL, 0xc02999999999999aULL},
                {"-2.2", "-100.2", "-3.8", "-5.2", "-12.2", "-12.8"})) {
            return 1;
        }
        const double tiny = static_cast<double>(
            std::numeric_limits<float>::denorm_min());
        const IEChangeSummary signed_zero{
            {-0.0, 0.0, -tiny}, {tiny, -0.0, tiny}};
        if (!check_display(
                "signed zero and sub-tenth underflow", signed_zero,
                {0x0000000000000000ULL, 0x8000000000000000ULL,
                 0x0000000000000000ULL, 0x8000000000000000ULL,
                 0x0000000000000000ULL, 0x8000000000000000ULL},
                {"0.0", "-0.0", "0.0", "-0.0", "0.0", "-0.0"})) {
            return 1;
        }
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double infinity = std::numeric_limits<double>::infinity();
        const IEChangeSummary nonfinite{{nan, infinity, -infinity},
                                        {infinity, -infinity, nan}};
        const IEChangeSummaryDisplay propagated =
            d::ie_change_summary_display(nonfinite);
        if (!std::isnan(propagated.information.minimum) ||
            !std::isinf(propagated.information.mean) ||
            std::signbit(propagated.information.mean) ||
            !std::isinf(propagated.information.maximum) ||
            !std::signbit(propagated.information.maximum) ||
            !std::isinf(propagated.energy.minimum) ||
            std::signbit(propagated.energy.minimum) ||
            !std::isinf(propagated.energy.mean) ||
            !std::signbit(propagated.energy.mean) ||
            !std::isnan(propagated.energy.maximum)) {
            std::cerr << "FAIL IE change summary display non-finite propagation\n";
            return 1;
        }
        checks += 6;
        auto valid_lower_hex = [](const std::string& text, std::size_t length) {
            if (text.size() != length) return false;
            for (const unsigned char ch : text) {
                if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) {
                    return false;
                }
            }
            return true;
        };
        std::ifstream summary_input(argv[23]);
        if (!summary_input) {
            std::cerr << "cannot open IE change summary display vectors: "
                      << argv[23] << "\n";
            return 66;
        }
        if (!std::getline(summary_input, line) ||
            line != "energy_minimum_stored_hex\tenergy_mean_stored_hex\t"
                    "energy_maximum_stored_hex\tinformation_minimum_stored_hex\t"
                    "information_mean_stored_hex\tinformation_maximum_stored_hex\t"
                    "energy_minimum_display_hex\tenergy_mean_display_hex\t"
                    "energy_maximum_display_hex\tinformation_minimum_display_hex\t"
                    "information_mean_display_hex\tinformation_maximum_display_hex\t"
                    "energy_minimum_native\tenergy_mean_native\tenergy_maximum_native\t"
                    "information_minimum_native\tinformation_mean_native\t"
                    "information_maximum_native\tresult_relative") {
            std::cerr << "unexpected IE change summary display history header\n";
            return 1;
        }
        while (std::getline(summary_input, line)) {
            std::istringstream row_stream(line);
            std::array<std::string, 19> cells;
            bool complete = true;
            for (std::size_t cell = 0; cell < 18; ++cell) {
                if (!std::getline(row_stream, cells[cell], '\t')) {
                    complete = false;
                    break;
                }
            }
            if (complete) complete = static_cast<bool>(std::getline(row_stream, cells[18]));
            std::string extra;
            if (!complete || std::getline(row_stream, extra) ||
                std::any_of(cells.begin(), cells.end(),
                            [](const std::string& cell) { return cell.empty(); })) {
                std::cerr << "FAIL malformed IE change summary display history row "
                          << ie_summary_display_rows << "\n";
                return 1;
            }
            std::array<double, 6> stored_values{};
            std::array<std::uint64_t, 6> expected_bits{};
            for (std::size_t field = 0; field < stored_values.size(); ++field) {
                if (!valid_lower_hex(cells[field], 8) ||
                    !valid_lower_hex(cells[6 + field], 16)) {
                    std::cerr << "FAIL IE change summary display history hex row "
                              << ie_summary_display_rows << " field " << field << "\n";
                    return 1;
                }
                const unsigned long raw =
                    std::stoul(cells[field], nullptr, 16);
                const std::uint32_t raw32 = static_cast<std::uint32_t>(raw);
                float narrowed = 0.0f;
                std::memcpy(&narrowed, &raw32, sizeof(narrowed));
                stored_values[field] = static_cast<double>(narrowed);
                expected_bits[field] =
                    std::stoull(cells[6 + field], nullptr, 16);
            }
            const IEChangeSummary stored{
                {stored_values[3], stored_values[4], stored_values[5]},
                {stored_values[0], stored_values[1], stored_values[2]}};
            const std::array<double, 6> actual =
                ordered(d::ie_change_summary_display(stored));
            for (std::size_t field = 0; field < actual.size(); ++field) {
                if (bits_of(actual[field]) != expected_bits[field]) {
                    std::cerr << "FAIL IE change summary display history bits row "
                              << ie_summary_display_rows << " field " << field
                              << " got=" << std::hex << bits_of(actual[field])
                              << " expected=" << expected_bits[field]
                              << std::dec << "\n";
                    return 1;
                }
            }
            checks += 6;
            for (std::size_t field = 0; field < actual.size(); ++field) {
                if (format_one(actual[field]) != cells[12 + field]) {
                    std::cerr << "FAIL IE change summary display history native row "
                              << ie_summary_display_rows << " field " << field
                              << " got=" << format_one(actual[field])
                              << " native=" << cells[12 + field] << "\n";
                    return 1;
                }
            }
            checks += 6;
            ie_summary_display_fields += 6;
            ++ie_summary_display_matches;
            ++ie_summary_display_rows;
        }
        if (ie_summary_display_rows != 1896 ||
            ie_summary_display_matches != ie_summary_display_rows ||
            ie_summary_display_fields != 11376) {
            std::cerr << "unexpected IE change summary display history counts\n";
            return 1;
        }
    }
    if (argc >= 25) {
        const auto two_decimals = [](double value) {
            char buffer[128];
            const int used = std::snprintf(buffer, sizeof(buffer), "%.2f", value);
            return used > 0 && static_cast<std::size_t>(used) < sizeof(buffer)
                       ? std::string(buffer)
                       : std::string();
        };
        const auto bits_of_double = [](double value) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        };
        const auto parse_hex = [](const std::string& hex, std::size_t width,
                                  std::uint64_t& output) {
            if (hex.size() != width ||
                hex.find_first_not_of("0123456789abcdef") != std::string::npos) {
                return false;
            }
            try {
                std::size_t used = 0;
                const unsigned long long parsed = std::stoull(hex, &used, 16);
                if (used != width) return false;
                output = static_cast<std::uint64_t>(parsed);
                return true;
            } catch (...) {
                return false;
            }
        };
        const double rounded_cases[] = {
            0.005, 0.015, 0.025, 0.035, 0.045, 0.055, 0.075,
            -0.005, -0.015, -0.045,
            0.125, 0.375, 0.625, 0.875,
            -0.125, -0.375, -0.625, -0.875,
            -0.004, -0.0051,
        };
        const char* const rounded_text[] = {
            "0.00", "0.01", "0.03", "0.04", "0.05", "0.05", "0.08",
            "-0.00", "-0.01", "-0.05",
            "0.12", "0.38", "0.62", "0.88",
            "-0.12", "-0.38", "-0.62", "-0.88",
            "-0.00", "-0.01",
        };
        static_assert(sizeof(rounded_cases) / sizeof(rounded_cases[0]) ==
                      sizeof(rounded_text) / sizeof(rounded_text[0]),
                      "concentration display vector count");
        for (std::size_t i = 0; i < sizeof(rounded_cases) / sizeof(rounded_cases[0]); ++i) {
            const double shown = d::concentration_display(rounded_cases[i]);
            if (!std::isfinite(shown) || two_decimals(shown) != rounded_text[i]) {
                std::cerr << "FAIL concentration display vector " << i
                          << " got=" << two_decimals(shown)
                          << " expected=" << rounded_text[i] << "\n";
                return 1;
            }
            ++checks;
        }
        const double positive_zero = d::concentration_display(0.0);
        const double negative_zero = d::concentration_display(-0.0);
        const double tiny = std::numeric_limits<float>::denorm_min();
        const double positive_underflow = d::concentration_display(static_cast<double>(tiny));
        const double negative_underflow = d::concentration_display(-static_cast<double>(tiny));
        if (bits_of_double(positive_zero) != 0u ||
            bits_of_double(negative_zero) != 0x8000000000000000ULL ||
            two_decimals(negative_zero) != "-0.00" ||
            bits_of_double(positive_underflow) != 0u ||
            bits_of_double(negative_underflow) != 0x8000000000000000ULL ||
            two_decimals(negative_underflow) != "-0.00") {
            std::cerr << "FAIL concentration display signed zero or underflow\n";
            return 1;
        }
        checks += 2;
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double positive_inf = std::numeric_limits<double>::infinity();
        const double negative_inf = -positive_inf;
        if (!std::isnan(d::concentration_display(nan)) ||
            d::concentration_display(positive_inf) != positive_inf ||
            d::concentration_display(negative_inf) != negative_inf ||
            d::concentration_display(1e300) != positive_inf ||
            d::concentration_display(-1e300) != negative_inf) {
            std::cerr << "FAIL concentration display non-finite propagation\n";
            return 1;
        }
        checks += 2;
        struct SourceBoundary {
            double fh_info_s;
            double stored;
            const char* shown_text;
        };
        const SourceBoundary source_boundaries[] = {
            {0.94875, 5.125, "5.12"},
            {0.99875, 0.125, "0.12"},
            {0.94625, 5.375, "5.38"},
        };
        for (const SourceBoundary& boundary : source_boundaries) {
            const double stored = d::concentration_value(boundary.fh_info_s);
            const double shown = d::concentration_display(stored);
            if (bits_of_double(stored) != bits_of_double(boundary.stored) ||
                !std::isfinite(shown) || two_decimals(shown) != boundary.shown_text) {
                std::cerr << "FAIL concentration display source chain\n";
                return 1;
            }
            ++checks;
        }

        std::ifstream display_input(argv[24]);
        if (!display_input) {
            std::cerr << "cannot open concentration display vectors: "
                      << argv[24] << "\n";
            return 66;
        }
        std::string display_line;
        if (!std::getline(display_input, display_line) ||
            display_line != "stored_f32_hex\tstored_widened_hex\tdisplay_rounded_hex\t"
                             "display_rounded_text\tnative_value_text\tresult_relative" ||
            display_line.find('\r') != std::string::npos) {
            std::cerr << "FAIL concentration display vector header\n";
            return 1;
        }
        while (std::getline(display_input, display_line)) {
            if (!display_line.empty() && display_line.back() == '\r') display_line.pop_back();
            if (display_line.empty()) continue;
            std::vector<std::string> cells;
            std::size_t begin = 0;
            while (true) {
                const std::size_t end = display_line.find('\t', begin);
                cells.push_back(display_line.substr(begin, end == std::string::npos
                                                           ? std::string::npos
                                                           : end - begin));
                if (end == std::string::npos) break;
                begin = end + 1;
            }
            if (cells.size() != 6 || cells[5].empty()) {
                std::cerr << "FAIL concentration display vector width row "
                          << concentration_display_rows << "\n";
                return 1;
            }
            std::uint64_t raw_bits = 0, widened_bits = 0, shown_bits = 0;
            if (!parse_hex(cells[0], 8, raw_bits) || !parse_hex(cells[1], 16, widened_bits) ||
                !parse_hex(cells[2], 16, shown_bits)) {
                std::cerr << "FAIL concentration display vector hex row "
                          << concentration_display_rows << "\n";
                return 1;
            }
            const std::uint32_t compressed = static_cast<std::uint32_t>(raw_bits);
            float stored = 0.0f;
            std::memcpy(&stored, &compressed, sizeof(stored));
            const double widened = static_cast<double>(stored);
            const double shown = d::concentration_display(widened);
            const std::string formatted = two_decimals(shown);
            if (bits_of_double(widened) != widened_bits ||
                bits_of_double(shown) != shown_bits ||
                formatted != cells[3] || formatted != cells[4] ||
                two_decimals(widened) != cells[4]) {
                std::cerr << "FAIL concentration display history row "
                          << concentration_display_rows << " stored=" << cells[0]
                          << " widened=" << std::hex << bits_of_double(widened)
                          << " displayed=" << bits_of_double(shown) << std::dec
                          << " got=" << formatted
                          << " expected=" << cells[3] << " native=" << cells[4] << "\n";
                return 1;
            }
            checks += 5;
            concentration_display_fields += 5;
            ++concentration_display_matches;
            ++concentration_display_rows;
        }
        if (concentration_display_rows != 1896 ||
            concentration_display_matches != concentration_display_rows ||
            concentration_display_fields != 9480) {
            std::cerr << "unexpected concentration display history counts\n";
            return 1;
        }
    }
    if (argc >= 26) {
        const auto two_decimals = [](double value) {
            char buffer[128];
            const int used = std::snprintf(buffer, sizeof(buffer), "%.2f", value);
            return used > 0 && static_cast<std::size_t>(used) < sizeof(buffer)
                       ? std::string(buffer)
                       : std::string();
        };
        const auto bits_of_double = [](double value) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        };
        const auto parse_hex = [](const std::string& hex, std::size_t width,
                                  std::uint64_t& output) {
            if (hex.size() != width ||
                hex.find_first_not_of("0123456789abcdef") != std::string::npos) {
                return false;
            }
            try {
                std::size_t used = 0;
                const unsigned long long parsed = std::stoull(hex, &used, 16);
                if (used != width) return false;
                output = static_cast<std::uint64_t>(parsed);
                return true;
            } catch (...) {
                return false;
            }
        };
        struct CorrelationDisplayBoundary {
            double stored;
            std::uint64_t expected_bits;
            const char* expected_text;
        };
        const CorrelationDisplayBoundary exact_ties[] = {
            {0.125, 0x3fbeb851eb851eb8ULL, "0.12"},
            {0.375, 0x3fd851eb851eb852ULL, "0.38"},
            {0.625, 0x3fe3d70a3d70a3d7ULL, "0.62"},
            {0.875, 0x3fec28f5c28f5c29ULL, "0.88"},
            {-0.125, 0xbfbeb851eb851eb8ULL, "-0.12"},
            {-0.375, 0xbfd851eb851eb852ULL, "-0.38"},
            {-0.625, 0xbfe3d70a3d70a3d7ULL, "-0.62"},
            {-0.875, 0xbfec28f5c28f5c29ULL, "-0.88"},
        };
        for (const CorrelationDisplayBoundary& boundary : exact_ties) {
            const double shown = d::ie_correlation_average_display(boundary.stored);
            if (bits_of_double(shown) != boundary.expected_bits ||
                two_decimals(shown) != boundary.expected_text) {
                std::cerr << "FAIL IE correlation average display tie got="
                          << two_decimals(shown) << " expected="
                          << boundary.expected_text << "\n";
                return 1;
            }
            ++checks;
        }
        struct CorrelationNarrowingCase {
            double stored;
            std::uint64_t expected_bits;
            const char* expected_text;
            const char* direct_text;
        };
        const CorrelationNarrowingCase narrowing_cases[] = {
            {0.0050000001, 0x0000000000000000ULL, "0.00", "0.01"},
            {0.3749999999, 0x3fd851eb851eb852ULL, "0.38", "0.37"},
            {0.6250000001, 0x3fe3d70a3d70a3d7ULL, "0.62", "0.63"},
            {-0.0050000001, 0x8000000000000000ULL, "-0.00", "-0.01"},
            {-0.1250000001, 0xbfbeb851eb851eb8ULL, "-0.12", "-0.13"},
        };
        for (const CorrelationNarrowingCase& boundary : narrowing_cases) {
            const double shown = d::ie_correlation_average_display(boundary.stored);
            if (bits_of_double(shown) != boundary.expected_bits ||
                two_decimals(shown) != boundary.expected_text ||
                two_decimals(boundary.stored) != boundary.direct_text) {
                std::cerr << "FAIL IE correlation average display binary32 input row got="
                          << two_decimals(shown) << " expected=" << boundary.expected_text
                          << " direct=" << two_decimals(boundary.stored) << "\n";
                return 1;
            }
            ++checks;
        }
        const double positive_zero = d::ie_correlation_average_display(0.0);
        const double negative_zero = d::ie_correlation_average_display(-0.0);
        const double tiny = std::numeric_limits<float>::denorm_min();
        const double positive_underflow =
            d::ie_correlation_average_display(static_cast<double>(tiny));
        const double negative_underflow =
            d::ie_correlation_average_display(-static_cast<double>(tiny));
        if (bits_of_double(positive_zero) != 0u ||
            bits_of_double(negative_zero) != 0x8000000000000000ULL ||
            two_decimals(positive_zero) != "0.00" ||
            two_decimals(negative_zero) != "-0.00" ||
            bits_of_double(positive_underflow) != 0u ||
            bits_of_double(negative_underflow) != 0x8000000000000000ULL ||
            two_decimals(negative_underflow) != "-0.00") {
            std::cerr << "FAIL IE correlation average display signed zero or underflow\n";
            return 1;
        }
        checks += 2;
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double positive_inf = std::numeric_limits<double>::infinity();
        const double negative_inf = -positive_inf;
        if (!std::isnan(d::ie_correlation_average_display(nan)) ||
            d::ie_correlation_average_display(positive_inf) != positive_inf ||
            d::ie_correlation_average_display(negative_inf) != negative_inf ||
            d::ie_correlation_average_display(1e300) != positive_inf ||
            d::ie_correlation_average_display(-1e300) != negative_inf) {
            std::cerr << "FAIL IE correlation average display non-finite propagation\n";
            return 1;
        }
        checks += 2;
        const double chain_i1[] = {0.009999994188547134, 0.015000006183981895};
        const double chain_e1[] = {1.0, 1.0};
        const double stored_mean = d::mean_ie_correlation(chain_i1, chain_e1, 2);
        const double shown_mean = d::ie_correlation_average_display(stored_mean);
        const double naive_raw_mean =
            (d::ie_correlation_value(chain_i1[0], chain_e1[0]) +
             d::ie_correlation_value(chain_i1[1], chain_e1[1])) / 2.0;
        if (bits_of_double(stored_mean) != 0x3fc0000000000000ULL ||
            bits_of_double(shown_mean) != 0x3fbeb851eb851eb8ULL ||
            two_decimals(shown_mean) != "0.12" ||
            two_decimals(naive_raw_mean) != "0.13") {
            std::cerr << "FAIL IE correlation average display accumulation chain got="
                      << two_decimals(shown_mean) << " naive="
                      << two_decimals(naive_raw_mean) << "\n";
            return 1;
        }
        ++checks;

        std::ifstream display_input(argv[25]);
        if (!display_input) {
            std::cerr << "cannot open IE correlation average display vectors: "
                      << argv[25] << "\n";
            return 66;
        }
        std::string display_line;
        if (!std::getline(display_input, display_line) ||
            display_line != "stored_mean_f32_hex\tstored_mean_widened_hex\t"
                             "display_rounded_hex\tdisplay_rounded_text\t"
                             "native_average_text\tresult_relative" ||
            display_line.find('\r') != std::string::npos) {
            std::cerr << "FAIL IE correlation average display vector header\n";
            return 1;
        }
        while (std::getline(display_input, display_line)) {
            if (!display_line.empty() && display_line.back() == '\r') display_line.pop_back();
            if (display_line.empty()) continue;
            std::vector<std::string> cells;
            std::size_t begin = 0;
            while (true) {
                const std::size_t end = display_line.find('\t', begin);
                cells.push_back(display_line.substr(begin, end == std::string::npos
                                                               ? std::string::npos
                                                               : end - begin));
                if (end == std::string::npos) break;
                begin = end + 1;
            }
            if (cells.size() != 6 || cells[5].empty()) {
                std::cerr << "FAIL IE correlation average display vector width row "
                          << ie_correlation_average_display_rows << "\n";
                return 1;
            }
            std::uint64_t raw_bits = 0, widened_bits = 0, shown_bits = 0;
            if (!parse_hex(cells[0], 8, raw_bits) ||
                !parse_hex(cells[1], 16, widened_bits) ||
                !parse_hex(cells[2], 16, shown_bits)) {
                std::cerr << "FAIL IE correlation average display vector hex row "
                          << ie_correlation_average_display_rows << "\n";
                return 1;
            }
            const std::uint32_t compressed = static_cast<std::uint32_t>(raw_bits);
            float stored = 0.0f;
            std::memcpy(&stored, &compressed, sizeof(stored));
            const double widened = static_cast<double>(stored);
            const double shown = d::ie_correlation_average_display(widened);
            const std::string formatted = two_decimals(shown);
            if (bits_of_double(widened) != widened_bits ||
                bits_of_double(shown) != shown_bits ||
                formatted != cells[3] || formatted != cells[4] ||
                two_decimals(widened) != cells[4]) {
                std::cerr << "FAIL IE correlation average display history row "
                          << ie_correlation_average_display_rows << " stored=" << cells[0]
                          << " widened=" << std::hex << bits_of_double(widened)
                          << " displayed=" << bits_of_double(shown) << std::dec
                          << " got=" << formatted
                          << " expected=" << cells[3] << " native=" << cells[4] << "\n";
                return 1;
            }
            checks += 5;
            ie_correlation_average_display_fields += 5;
            ++ie_correlation_average_display_matches;
            ++ie_correlation_average_display_rows;
        }
        if (ie_correlation_average_display_rows != 1896 ||
            ie_correlation_average_display_matches != ie_correlation_average_display_rows ||
            ie_correlation_average_display_fields != 9480) {
            std::cerr << "unexpected IE correlation average display history counts\n";
            return 1;
        }
    }
    if (argc >= 27) {
        const auto two_decimals = [](double value) {
            char buffer[128];
            const int used = std::snprintf(buffer, sizeof(buffer), "%.2f", value);
            return used > 0 && static_cast<std::size_t>(used) < sizeof(buffer)
                       ? std::string(buffer)
                       : std::string();
        };
        const auto bits_of_double = [](double value) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        };
        const auto parse_hex = [](const std::string& hex, std::size_t width,
                                  std::uint64_t& output) {
            if (hex.size() != width ||
                hex.find_first_not_of("0123456789abcdef") != std::string::npos) {
                return false;
            }
            try {
                std::size_t used = 0;
                const unsigned long long parsed = std::stoull(hex, &used, 16);
                if (used != width) return false;
                output = static_cast<std::uint64_t>(parsed);
                return true;
            } catch (...) {
                return false;
            }
        };
        struct CommentTie {
            double stored;
            std::uint64_t positive_bits;
            const char* positive_text;
        };
        const CommentTie ties[] = {
            {0.125, 0x3fbeb851eb851eb8ULL, "0.12"},
            {0.375, 0x3fd851eb851eb852ULL, "0.38"},
            {0.625, 0x3fe3d70a3d70a3d7ULL, "0.62"},
            {0.875, 0x3fec28f5c28f5c29ULL, "0.88"},
        };
        for (const CommentTie& tie : ties) {
            const d::IEChangeCommentDisplay shown =
                d::ie_change_comment_display(tie.stored, -tie.stored);
            const std::string negative = std::string("-") + tie.positive_text;
            if (bits_of_double(shown.first) != tie.positive_bits ||
                bits_of_double(shown.second) !=
                    (tie.positive_bits | 0x8000000000000000ULL) ||
                two_decimals(shown.first) != tie.positive_text ||
                two_decimals(shown.second) != negative) {
                std::cerr << "FAIL IE change comment display tie got=("
                          << two_decimals(shown.first) << ","
                          << two_decimals(shown.second) << ") expected=("
                          << tie.positive_text << "," << negative << ")\n";
                return 1;
            }
            ++checks;
        }
        struct CommentNarrowing {
            double input;
            std::uint64_t expected_bits;
            const char* expected_text;
            const char* direct_text;
        };
        const CommentNarrowing narrowing[] = {
            {0.0050000001, 0x0000000000000000ULL, "0.00", "0.01"},
            {0.3749999999, 0x3fd851eb851eb852ULL, "0.38", "0.37"},
            {0.6250000001, 0x3fe3d70a3d70a3d7ULL, "0.62", "0.63"},
            {-0.0050000001, 0x8000000000000000ULL, "-0.00", "-0.01"},
            {-0.1250000001, 0xbfbeb851eb851eb8ULL, "-0.12", "-0.13"},
        };
        for (const CommentNarrowing& item : narrowing) {
            const d::IEChangeCommentDisplay shown =
                d::ie_change_comment_display(item.input, item.input);
            if (bits_of_double(shown.first) != item.expected_bits ||
                bits_of_double(shown.second) != item.expected_bits ||
                two_decimals(shown.first) != item.expected_text ||
                two_decimals(shown.second) != item.expected_text ||
                two_decimals(item.input) != item.direct_text) {
                std::cerr << "FAIL IE change comment display narrowing got=("
                          << two_decimals(shown.first) << ","
                          << two_decimals(shown.second) << ") expected="
                          << item.expected_text << " direct=" << item.direct_text << "\n";
                return 1;
            }
            ++checks;
        }
        const double tiny = std::numeric_limits<float>::denorm_min();
        const d::IEChangeCommentDisplay signed_zero =
            d::ie_change_comment_display(0.0, -0.0);
        const d::IEChangeCommentDisplay tiny_rounding =
            d::ie_change_comment_display(static_cast<double>(tiny),
                                         -static_cast<double>(tiny));
        if (bits_of_double(signed_zero.first) != 0u ||
            bits_of_double(signed_zero.second) != 0x8000000000000000ULL ||
            two_decimals(signed_zero.first) != "0.00" ||
            two_decimals(signed_zero.second) != "-0.00") {
            std::cerr << "FAIL IE change comment display signed zero\n";
            return 1;
        }
        ++checks;
        if (bits_of_double(tiny_rounding.first) != 0u ||
            bits_of_double(tiny_rounding.second) != 0x8000000000000000ULL ||
            two_decimals(tiny_rounding.first) != "0.00" ||
            two_decimals(tiny_rounding.second) != "-0.00") {
            std::cerr << "FAIL IE change comment display denormal underflow\n";
            return 1;
        }
        ++checks;
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double positive_inf = std::numeric_limits<double>::infinity();
        const double negative_inf = -positive_inf;
        d::IEChangeCommentDisplay shown = d::ie_change_comment_display(nan, 0.125);
        if (!std::isnan(shown.first) ||
            bits_of_double(shown.second) != 0x3fbeb851eb851eb8ULL ||
            two_decimals(shown.second) != "0.12") {
            std::cerr << "FAIL IE change comment display first NaN propagation\n";
            return 1;
        }
        ++checks;
        shown = d::ie_change_comment_display(positive_inf, -0.625);
        if (shown.first != positive_inf ||
            bits_of_double(shown.second) != 0xbfe3d70a3d70a3d7ULL ||
            two_decimals(shown.second) != "-0.62") {
            std::cerr << "FAIL IE change comment display +inf propagation\n";
            return 1;
        }
        ++checks;
        shown = d::ie_change_comment_display(0.375, negative_inf);
        if (bits_of_double(shown.first) != 0x3fd851eb851eb852ULL ||
            two_decimals(shown.first) != "0.38" || shown.second != negative_inf) {
            std::cerr << "FAIL IE change comment display second -inf propagation\n";
            return 1;
        }
        ++checks;
        shown = d::ie_change_comment_display(1e300, -1e300);
        if (shown.first != positive_inf || shown.second != negative_inf) {
            std::cerr << "FAIL IE change comment display narrowing overflow\n";
            return 1;
        }
        ++checks;
        shown = d::ie_change_comment_display(0.625, nan);
        if (bits_of_double(shown.first) != 0x3fe3d70a3d70a3d7ULL ||
            two_decimals(shown.first) != "0.62" || !std::isnan(shown.second)) {
            std::cerr << "FAIL IE change comment display second NaN propagation\n";
            return 1;
        }
        ++checks;
        const d::IEChangeComment stored_chain =
            d::ie_change_comment_values(0.005, -0.375);
        shown = d::ie_change_comment_display(stored_chain.first, stored_chain.second);
        if (bits_of_double(stored_chain.first) != 0x3f747ae140000000ULL ||
            bits_of_double(stored_chain.second) != 0xbfd8000000000000ULL ||
            bits_of_double(shown.first) != 0u ||
            bits_of_double(shown.second) != 0xbfd851eb851eb852ULL ||
            two_decimals(shown.first) != "0.00" ||
            two_decimals(shown.second) != "-0.38" ||
            two_decimals(0.005) != "0.01") {
            std::cerr << "FAIL IE change comment display first stored chain\n";
            return 1;
        }
        ++checks;
        const d::IEChangeComment stored_chain_second =
            d::ie_change_comment_values(0.994999999, 0.6250000001);
        shown = d::ie_change_comment_display(stored_chain_second.first,
                                             stored_chain_second.second);
        if (bits_of_double(stored_chain_second.first) != 0x3fefd70a40000000ULL ||
            bits_of_double(stored_chain_second.second) != 0x3fe4000000000000ULL ||
            bits_of_double(shown.first) != 0x3ff0000000000000ULL ||
            bits_of_double(shown.second) != 0x3fe3d70a3d70a3d7ULL ||
            two_decimals(shown.first) != "1.00" ||
            two_decimals(shown.second) != "0.62" ||
            two_decimals(0.994999999) != "0.99") {
            std::cerr << "FAIL IE change comment display second stored chain\n";
            return 1;
        }
        ++checks;

        std::ifstream display_input(argv[26]);
        if (!display_input) {
            std::cerr << "cannot open IE change comment display vectors: "
                      << argv[26] << "\n";
            return 66;
        }
        std::string display_line;
        if (!std::getline(display_input, display_line) ||
            display_line != "first_stored_f32_hex\tsecond_stored_f32_hex\t"
                             "first_display_hex\tsecond_display_hex\t"
                             "first_display_text\tsecond_display_text\t"
                             "text_pair\tnative_comment_text\tresult_relative" ||
            display_line.find('\r') != std::string::npos) {
            std::cerr << "FAIL IE change comment display vector header\n";
            return 1;
        }
        while (std::getline(display_input, display_line)) {
            if (!display_line.empty() && display_line.back() == '\r') display_line.pop_back();
            if (display_line.empty()) continue;
            std::vector<std::string> cells;
            std::size_t begin = 0;
            while (true) {
                const std::size_t end = display_line.find('\t', begin);
                cells.push_back(display_line.substr(begin, end == std::string::npos
                                                               ? std::string::npos
                                                               : end - begin));
                if (end == std::string::npos) break;
                begin = end + 1;
            }
            if (cells.size() != 9 || cells[8].empty()) {
                std::cerr << "FAIL IE change comment display vector width row "
                          << ie_comment_display_rows << "\n";
                return 1;
            }
            std::uint64_t first_bits = 0, second_bits = 0;
            std::uint64_t first_shown_bits = 0, second_shown_bits = 0;
            if (!parse_hex(cells[0], 8, first_bits) ||
                !parse_hex(cells[1], 8, second_bits) ||
                !parse_hex(cells[2], 16, first_shown_bits) ||
                !parse_hex(cells[3], 16, second_shown_bits)) {
                std::cerr << "FAIL IE change comment display vector hex row "
                          << ie_comment_display_rows << "\n";
                return 1;
            }
            const std::uint32_t first_compressed = static_cast<std::uint32_t>(first_bits);
            const std::uint32_t second_compressed = static_cast<std::uint32_t>(second_bits);
            float first_stored = 0.0f, second_stored = 0.0f;
            std::memcpy(&first_stored, &first_compressed, sizeof(first_stored));
            std::memcpy(&second_stored, &second_compressed, sizeof(second_stored));
            const d::IEChangeCommentDisplay displayed = d::ie_change_comment_display(
                static_cast<double>(first_stored), static_cast<double>(second_stored));
            const std::string first_text = two_decimals(displayed.first);
            const std::string second_text = two_decimals(displayed.second);
            const std::string pair = "(" + first_text + "," + second_text + ")";
            if (bits_of_double(displayed.first) != first_shown_bits ||
                bits_of_double(displayed.second) != second_shown_bits ||
                first_text != cells[4] || second_text != cells[5] ||
                pair != cells[6] || pair != cells[7]) {
                std::cerr << "FAIL IE change comment display history row "
                          << ie_comment_display_rows << " first=" << cells[0]
                          << " second=" << cells[1] << " got=" << pair
                          << " expected=" << cells[6] << " native=" << cells[7] << "\n";
                return 1;
            }
            checks += 6;
            ++ie_comment_display_matches;
            ++ie_comment_display_rows;
        }
        if (ie_comment_display_rows != 1896 ||
            ie_comment_display_matches != ie_comment_display_rows) {
            std::cerr << "unexpected IE change comment display history counts\n";
            return 1;
        }
    }
    std::cout << "PASS derived_vectors=" << rows << " checks=" << checks
              << " max_level_rounding_error=" << std::setprecision(12) << worst_level
              << " max_pleasure_abs_error=" << worst_pleasure
              << " pleasure_tolerance=0.0003";
    if (argc >= 3) {
        std::cout << " vitality_history_rows=" << history_rows
                  << " vitality_low=" << history_low
                  << " vitality_normal=" << history_normal
                  << " vitality_high=" << history_high;
    }
    if (argc >= 4) {
        std::cout << " emotional_variation_history_rows=" << emotional_rows
                  << " emotional_very_low=" << emotional_very_low
                  << " emotional_very_stable=" << emotional_very_stable
                  << " emotional_stable=" << emotional_stable
                  << " emotional_unstable=" << emotional_unstable
                  << " emotional_very_unstable=" << emotional_very_unstable;
    }
    if (argc >= 5) {
        std::cout << " concentration_history_rows=" << concentration_rows
                  << " concentration_low=" << concentration_low
                  << " concentration_normal=" << concentration_normal
                  << " concentration_high=" << concentration_high;
    }
    if (argc >= 6) {
        std::cout << " psych_factor_history_rows=" << psych_rows
                  << " psych_factor_low=" << psych_low
                  << " psych_factor_normal=" << psych_normal
                  << " psych_factor_high=" << psych_high;
    }
    if (argc >= 7) {
        std::cout << " pleasure_history_rows=" << pleasure_rows
                  << " pleasure_history_text_matches=" << pleasure_text_matches
                  << " pleasure_history_binary32_matches=" << pleasure_binary32_matches
                  << " max_pleasure_history_abs_error=" << pleasure_history_worst
                  << " pleasure_history_tolerance=1e-06";
    }
    if (argc >= 8) {
        std::cout << " mind_excess_history_rows=" << y_history_rows
                  << " mind_excess_history_mismatches=0";
    }
    if (argc >= 9) {
        std::cout << " mind_anchor_history_rows=" << anchor_history_rows
                  << " mind_anchor_history_mismatches=0";
    }
    if (argc >= 10) {
        std::cout << " mind_base_history_rows=" << base_history_rows
                  << " mind_base_text_value_differences=" << base_text_differences
                  << " mind_base_documented_boundary_text_residuals=0";
    }
    if (argc >= 11) {
        std::cout << " view_result_history_rows=" << view_result_rows
                  << " view_result_brain_binary32_matches=" << view_result_brain_bits
                  << " view_result_brain_text_matches=" << view_result_brain_texts
                  << " view_result_concentration_binary32_matches="
                  << view_result_concentration_bits
                  << " view_result_concentration_text_matches="
                  << view_result_concentration_texts;
    }
    if (argc >= 12) {
        std::cout << " view_result_brain_state_rows=" << view_result_state_rows
                  << " view_result_brain_state_matches=" << view_result_state_matches;
    }
    if (argc >= 13) {
        std::cout << " mind_fh_history_rows=" << fh_rows
                  << " mind_fh_history_matches=" << fh_matches
                  << " mind_fh_history_curves=" << fh_curves;
    }
    if (argc >= 14) {
        std::cout << " examination_result_history_rows=" << examination_rows
                  << " examination_result_history_matches=" << examination_matches;
    }
    if (argc >= 15) {
        std::cout << " energy_curve_history_rows=" << energy_curve_rows
                  << " energy_curve_history_points=" << energy_curve_matches
                  << " energy_curve_history_reports=1896";
    }
    if (argc >= 16) {
        std::cout << " normal_reference_history_rows=" << reference_curve_rows
                  << " normal_reference_binary32_text_matches=" << reference_curve_matches;
    }
    if (argc >= 17) {
        std::cout << " vitality_reference_history_rows=" << vitality_reference_rows
                  << " vitality_reference_history_matches=" << vitality_reference_matches
                  << " concentration_reference_history_rows=" << concentration_reference_rows
                  << " concentration_reference_history_matches=" << concentration_reference_matches;
    }
    if (argc >= 18) {
        std::cout << " emotional_source_boundary_rows=" << emotional_source_rows
                  << " emotional_source_boundary_matches=" << emotional_source_matches;
    }
    if (argc >= 19) {
        std::cout << " ie_comment_history_rows=" << ie_comment_rows
                  << " ie_comment_history_matches=" << ie_comment_matches;
    }
    if (argc >= 20) {
        std::cout << " ie_curve_history_frames=" << ie_curve_frames
                  << " ie_curve_history_matches=" << ie_curve_matches
                  << " ie_curve_native_coordinates=" << ie_curve_coordinates;
    }
    if (argc >= 21) {
        std::cout << " brain_series_history_rows=" << brain_series_rows
                  << " brain_series_history_matches=" << brain_series_matches
                  << " brain_series_history_fields=" << brain_series_fields;
    }
    if (argc >= 22) {
        std::cout << " brain_level_display_history_rows=" << brain_level_display_rows
                  << " brain_level_display_history_matches=" << brain_level_display_matches;
    }
    if (argc >= 23) {
        std::cout << " ie_correlation_curve_history_frames=" << ie_correlation_frames
                  << " ie_correlation_curve_history_matches=" << ie_correlation_matches
                  << " ie_correlation_curve_native_coordinates="
                  << ie_correlation_coordinates;
    }
    if (argc >= 24) {
        std::cout << " ie_summary_display_history_rows=" << ie_summary_display_rows
                  << " ie_summary_display_history_matches=" << ie_summary_display_matches
                  << " ie_summary_display_history_fields=" << ie_summary_display_fields;
    }
    if (argc >= 25) {
        std::cout << " concentration_display_history_rows=" << concentration_display_rows
                  << " concentration_display_history_matches=" << concentration_display_matches
                  << " concentration_display_history_fields=" << concentration_display_fields;
    }
    if (argc >= 26) {
        std::cout << " ie_correlation_average_display_history_rows="
                  << ie_correlation_average_display_rows
                  << " ie_correlation_average_display_history_matches="
                  << ie_correlation_average_display_matches
                  << " ie_correlation_average_display_history_fields="
                  << ie_correlation_average_display_fields;
    }
    if (argc >= 27) {
        std::cout << " ie_comment_display_history_rows=" << ie_comment_display_rows
                  << " ie_comment_display_history_matches=" << ie_comment_display_matches;
    }
    std::cout << "\n";
    return 0;
}
