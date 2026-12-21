#include "vibra/f6f9_report_groups_candidate.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <vector>

namespace vibra::portable {
namespace {
constexpr const char* kSchema = "vibra.portable-report-groups-candidate/v1";
constexpr const char* kScope = "portable_own_raw_f6_raw_f9_groups_candidate_not_native_xml";
constexpr const char* kRule =
    "M=latest 28; M1=oldest 14; M2=newest 14; "
    "F6.M=median(raw F6), F6.S=population sigma(raw F6), F6.Vi=F6.S/F6.M; "
    "F9.M=min(binary32(10*F6.S),1), F9.S=population sigma(raw F9), F9.Vi=F9.S/F9.M; "
    "all divisions binary32";
constexpr const char* kWarning =
    "R83-observed native group arithmetic applied to this portable stream's own "
    "published F6 and F9 pairs. The portable raw upstream is not native-bit-equal; "
    "this is not a native-compatible M.xml factor table or a vendor report.";

std::uint32_t bits_of(float value) {
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "binary32 expected");
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::string hex_bits(float value) {
    std::ostringstream text;
    text << "0x" << std::uppercase << std::hex << std::setfill('0')
         << std::setw(8) << bits_of(value);
    return text.str();
}

std::string json_string(const std::string& text) {
    std::ostringstream out;
    out << '"';
    for (const unsigned char ch : text) {
        if (ch == '"' || ch == '\\') out << '\\' << static_cast<char>(ch);
        else if (ch >= 0x20 && ch <= 0x7e) out << static_cast<char>(ch);
        else out << '?';
    }
    out << '"';
    return out.str();
}

std::string measurement_json(float value) {
    std::ostringstream out;
    out << "{\"value\":" << std::setprecision(std::numeric_limits<double>::max_digits10)
        << static_cast<double>(value) << ",\"binary32_bits\":\"" << hex_bits(value) << "\"}";
    return out.str();
}

bool summarize(const float* values, std::size_t count, ReportRawMoments& result) {
    double total = 0.0;
    for (std::size_t i = 0; i < count; ++i) total += static_cast<double>(values[i]);
    const float mean = static_cast<float>(total / static_cast<double>(count));
    if (!std::isfinite(mean)) return false;
    double squares = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const float difference = values[i] - mean;
        const double extended = static_cast<double>(difference);
        squares += extended * extended;
    }
    const double variance = squares / static_cast<double>(count);
    const float sigma = (std::isfinite(variance) && variance >= 0.0)
                            ? static_cast<float>(std::sqrt(variance))
                            : std::numeric_limits<float>::quiet_NaN();
    if (!std::isfinite(sigma) || sigma < 0.0f) return false;
    std::vector<float> ordered(values, values + count);
    std::sort(ordered.begin(), ordered.end());
    const float middle_sum = ordered[count / 2 - 1] + ordered[count / 2];
    const float median = middle_sum * 0.5f;
    if (!std::isfinite(median)) return false;
    result = {mean, sigma, median};
    return true;
}
}  // namespace

void F6F9ReportGroupsAccumulator::add_published(float f6, float f9) {
    if (failed_) return;
    ++published_rows_;
    const auto fail = [this](const char* reason) {
        failed_ = true;
        failed_at_rows_ = published_rows_;
        reason_ = reason;
    };
    if (!std::isfinite(f6) || !std::isfinite(f9)) {
        fail("published f6 or f9 is not finite");
        return;
    }
    if (f6 < 0.0f || f9 < 0.0f) {
        fail("published f6 or f9 is negative");
        return;
    }
    if (f6 == 0.0f || f9 == 0.0f) {
        if (prepared_pairs_ != 0) {
            fail("non-leading zero in f6 or f9 has unknown lifecycle");
        } else {
            ++leading_zero_pairs_;
        }
        return;
    }
    ring_[next_] = {f6, f9};
    next_ = (next_ + 1) % ring_.size();
    if (retained_ < ring_.size()) ++retained_;
    ++prepared_pairs_;
}

ReportGroupsCandidate F6F9ReportGroupsAccumulator::finish() const {
    ReportGroupsCandidate result;
    result.published_rows = failed_ ? failed_at_rows_ : published_rows_;
    result.leading_zero_pairs_dropped = leading_zero_pairs_;
    result.prepared_sample_pairs = prepared_pairs_;
    if (failed_) {
        result.reason = reason_;
        return result;
    }
    if (retained_ < ReportGroupsCandidate::window_pairs) {
        result.reason = "fewer than 28 positive paired readings";
        return result;
    }
    for (std::size_t i = 0; i < ReportGroupsCandidate::window_pairs; ++i) {
        const PublishedPair& pair = ring_[(next_ + i) % ring_.size()];
        result.selected_f6[i] = pair.f6;
        result.selected_f9[i] = pair.f9;
    }
    for (std::size_t group = 0; group < result.groups.size(); ++group) {
        const std::size_t first = group == 2 ? ReportGroupsCandidate::half_pairs : 0;
        const std::size_t count = group == 0 ? ReportGroupsCandidate::window_pairs
                                             : ReportGroupsCandidate::half_pairs;
        ReportGroupFactors& factors = result.groups[group];
        if (!summarize(result.selected_f6.data() + first, count, factors.raw_f6) ||
            !summarize(result.selected_f9.data() + first, count, factors.raw_f9)) {
            result.reason = "raw moment is not finite binary32";
            return result;
        }
        if (factors.raw_f6.median <= 0.0f || factors.raw_f9.median <= 0.0f) {
            result.reason = "raw median is not finite positive binary32";
            return result;
        }
        factors.f6_m = factors.raw_f6.median;
        factors.f6_s = factors.raw_f6.population_sigma;
        factors.f6_vi = factors.f6_s / factors.f6_m;
        const float scaled = factors.f6_s * 10.0f;
        factors.f9_m = scaled < 1.0f ? scaled : 1.0f;
        factors.f9_s = factors.raw_f9.population_sigma;
        factors.f9_vi = factors.f9_s / factors.f9_m;
        if (!std::isfinite(factors.f6_vi) || !std::isfinite(factors.f9_m) ||
            factors.f9_m <= 0.0f || !std::isfinite(factors.f9_vi)) {
            result.reason = "normalized F9 factor is not finite positive binary32";
            return result;
        }
        factors.first_chronological_index = first;
        factors.count = count;
    }
    result.available = true;
    return result;
}

bool write_report_groups_candidate_json(
    const ReportGroupsCandidate& candidate, const std::string& path) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "{\n"
        << "  \"schema\":\"" << kSchema << "\",\n"
        << "  \"status\":\"" << (candidate.available ? "available" : "unavailable") << "\",\n"
        << "  \"native_compatible\":false,\n"
        << "  \"scope\":\"" << kScope << "\",\n"
        << "  \"source_measurements\":[\"f6\",\"f9\"],\n";
    if (!candidate.available) {
        out << "  \"reason\":" << json_string(candidate.reason) << ",\n"
            << "  \"published_rows\":" << candidate.published_rows << ",\n"
            << "  \"leading_zero_pairs_dropped\":" << candidate.leading_zero_pairs_dropped << ",\n"
            << "  \"prepared_sample_pairs\":" << candidate.prepared_sample_pairs << ",\n"
            << "  \"window_pairs_required\":28,\n"
            << "  \"groups\":null\n}\n";
        return static_cast<bool>(out);
    }
    out << "  \"warning\":" << json_string(kWarning) << ",\n"
        << "  \"rule\":" << json_string(kRule) << ",\n"
        << "  \"published_rows\":" << candidate.published_rows << ",\n"
        << "  \"leading_zero_pairs_dropped\":" << candidate.leading_zero_pairs_dropped << ",\n"
        << "  \"prepared_sample_pairs\":" << candidate.prepared_sample_pairs << ",\n"
        << "  \"window_pairs_required\":28,\n"
        << "  \"scope_note\":\"latest 28 positive paired published rows; repeat positive pairs are retained\",\n"
        << "  \"selected_binary32_bits\":{\n";
    for (int channel = 0; channel < 2; ++channel) {
        const auto& values = channel == 0 ? candidate.selected_f6 : candidate.selected_f9;
        out << "    \"" << (channel == 0 ? "f6" : "f9") << "\":[";
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i) out << ',';
            out << '"' << hex_bits(values[i]) << '"';
        }
        out << "]" << (channel == 0 ? "," : "") << "\n";
    }
    out << "  },\n  \"groups\":{\n";
    constexpr const char* names[3] = {"M", "M1", "M2"};
    for (std::size_t g = 0; g < candidate.groups.size(); ++g) {
        const ReportGroupFactors& f = candidate.groups[g];
        out << "    \"" << names[g] << "\":{\n"
            << "      \"selection\":{\"first_chronological_index\":" << f.first_chronological_index
            << ",\"count\":" << f.count << "},\n"
            << "      \"raw_f6\":{\"mean\":" << measurement_json(f.raw_f6.mean)
            << ",\"population_sigma\":" << measurement_json(f.raw_f6.population_sigma)
            << ",\"median\":" << measurement_json(f.raw_f6.median) << "},\n"
            << "      \"raw_f9\":{\"mean\":" << measurement_json(f.raw_f9.mean)
            << ",\"population_sigma\":" << measurement_json(f.raw_f9.population_sigma)
            << ",\"median\":" << measurement_json(f.raw_f9.median) << "},\n"
            << "      \"F6\":{\"M\":" << measurement_json(f.f6_m)
            << ",\"S\":" << measurement_json(f.f6_s) << ",\"Vi\":" << measurement_json(f.f6_vi) << "},\n"
            << "      \"F9\":{\"M\":" << measurement_json(f.f9_m)
            << ",\"S\":" << measurement_json(f.f9_s) << ",\"Vi\":" << measurement_json(f.f9_vi) << "}\n"
            << "    }" << (g + 1 == candidate.groups.size() ? "\n" : ",\n");
    }
    out << "  }\n}\n";
    return static_cast<bool>(out);
}

}  // namespace vibra::portable
