#include "vibra/f6_report_factor_accumulator.hpp"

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
constexpr const char* kSchema = "vibra.portable-normalized-f6-candidate/v1";
constexpr const char* kScope = "portable_own_raw_f6_normalization_candidate_not_native_xml";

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
        else out << "?";
    }
    out << '"';
    return out.str();
}

std::string measurement_json(float value) {
    std::ostringstream out;
    // Emit the exact value of the binary32 promoted to binary64.  Parsing the
    // JSON number as double therefore recovers the same value as Python's
    // struct.unpack("<f", ...) representation, not just a 9-digit prefix.
    out << "{\"value\":" << std::setprecision(std::numeric_limits<double>::max_digits10)
        << static_cast<double>(value) << ",\"binary32_bits\":\"" << hex_bits(value) << "\"}";
    return out.str();
}
}  // namespace

void F6ReportFactorAccumulator::add_published(float f6) {
    if (failed_) return;
    ++published_rows_;
    if (!std::isfinite(f6)) {
        failed_ = true;
        failed_at_rows_ = published_rows_;
        reason_ = "published f6 is not finite";
        return;
    }
    if (f6 < 0.0f) {
        failed_ = true;
        failed_at_rows_ = published_rows_;
        reason_ = "published f6 is negative";
        return;
    }
    if (f6 == 0.0f) {
        if (positive_changes_ != 0) {
            failed_ = true;
            failed_at_rows_ = published_rows_;
            reason_ = "non-leading zero has unknown lifecycle";
        } else {
            ++leading_zeros_;
        }
        return;
    }
    const std::uint32_t bits = bits_of(f6);
    if (have_previous_positive_ && bits == previous_positive_bits_) {
        ++collapsed_;
        return;
    }
    have_previous_positive_ = true;
    previous_positive_bits_ = bits;
    ++positive_changes_;
    tail_[next_] = f6;
    next_ = (next_ + 1) % tail_.size();
    if (tail_count_ < tail_.size()) ++tail_count_;
}

F6ReportFactorCandidate F6ReportFactorAccumulator::finish() const {
    F6ReportFactorCandidate result;
    if (failed_) {
        result.reason = reason_;
        result.published_rows = failed_at_rows_;
        return result;
    }
    result.published_rows = published_rows_;
    result.leading_zeros_dropped = leading_zeros_;
    result.consecutive_equal_collapsed = collapsed_;
    result.prepared_samples = positive_changes_;
    if (tail_count_ < tail_.size()) {
        result.reason = "fewer than 14 positive change samples";
        return result;
    }
    // Recover chronological order from the ring before doing any arithmetic.
    const std::size_t oldest = next_;
    for (std::size_t i = 0; i < result.selected_tail.size(); ++i) {
        result.selected_tail[i] = tail_[(oldest + i) % tail_.size()];
    }

    double total = 0.0;
    for (const float value : result.selected_tail) total += static_cast<double>(value);
    const float mean = static_cast<float>(total / static_cast<double>(result.selected_tail.size()));
    if (!std::isfinite(mean)) {
        result.reason = "full-window mean is not finite binary32";
        return result;
    }
    double squares = 0.0;
    for (const float value : result.selected_tail) {
        const float difference = value - mean;  // binary32 centred difference
        const double extended = static_cast<double>(difference);
        squares += extended * extended;
    }
    const double variance = squares / static_cast<double>(result.selected_tail.size());
    const float sigma = (std::isfinite(variance) && variance >= 0.0)
                            ? static_cast<float>(std::sqrt(variance))
                            : std::numeric_limits<float>::quiet_NaN();
    if (!std::isfinite(sigma) || sigma < 0.0f) {
        result.reason = "population sigma is not finite nonnegative binary32";
        return result;
    }
    std::vector<float> ordered(result.selected_tail.begin(), result.selected_tail.end());
    std::sort(ordered.begin(), ordered.end());
    const float middle_sum = ordered[ordered.size() / 2 - 1] + ordered[ordered.size() / 2];
    const float normalized_m = middle_sum * 0.5f;
    if (!std::isfinite(normalized_m) || normalized_m <= 0.0f) {
        result.reason = "median is not finite positive binary32";
        return result;
    }
    const float vi = sigma / normalized_m;
    if (!std::isfinite(vi)) {
        result.reason = "Vi is not finite binary32";
        return result;
    }
    result.full_window_mean = mean;
    result.population_sigma = sigma;
    result.normalized_m = normalized_m;
    result.vi = vi;
    result.available = true;
    return result;
}

bool write_f6_report_factor_candidate_json(
    const F6ReportFactorCandidate& candidate, const std::string& path) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "{\n"
        << "  \"schema\":\"" << kSchema << "\",\n"
        << "  \"status\":\"" << (candidate.available ? "available" : "unavailable") << "\",\n"
        << "  \"native_compatible\":false,\n"
        << "  \"scope\":\"" << kScope << "\",\n"
        << "  \"source_measurement\":\"f6\",\n";
    if (!candidate.available) {
        out << "  \"reason\":" << json_string(candidate.reason) << ",\n"
            << "  \"published_rows\":" << candidate.published_rows << ",\n"
            << "  \"window_size_required\":14,\n"
            << "  \"F6\":null\n}\n";
        return static_cast<bool>(out);
    }
    out << "  \"warning\":\"Arithmetic recovered from native F6 report updates, applied to portable published F6 values. This is not a native-compatible M.xml factor or a vendor report.\",\n"
        << "  \"rule\":\"F6 M = binary32 mean of two middle ordered values; S = population sigma; Vi = S/M\",\n"
        << "  \"published_rows\":" << candidate.published_rows << ",\n"
        << "  \"prepared_samples\":" << candidate.prepared_samples << ",\n"
        << "  \"leading_zeros_dropped\":" << candidate.leading_zeros_dropped << ",\n"
        << "  \"consecutive_equal_collapsed\":" << candidate.consecutive_equal_collapsed << ",\n"
        << "  \"window_size_required\":14,\n"
        << "  \"selected_tail_binary32_bits\":[";
    for (std::size_t i = 0; i < candidate.selected_tail.size(); ++i) {
        if (i) out << ',';
        out << '"' << hex_bits(candidate.selected_tail[i]) << '"';
    }
    out << "],\n"
        << "  \"full_window\":{\"mean\":" << measurement_json(candidate.full_window_mean)
        << ",\"population_sigma\":" << measurement_json(candidate.population_sigma) << "},\n"
        << "  \"F6\":{\"M\":" << measurement_json(candidate.normalized_m)
        << ",\"S\":" << measurement_json(candidate.population_sigma)
        << ",\"Vi\":" << measurement_json(candidate.vi) << "}\n"
        << "}\n";
    return static_cast<bool>(out);
}

}  // namespace vibra::portable
