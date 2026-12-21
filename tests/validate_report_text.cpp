#include "vibra/report_text.hpp"

#include <array>
#include <charconv>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace report = vibra::portable::report;
namespace derived = vibra::portable::derived;

namespace {

int fail(std::size_t line, const char* message) {
    std::cerr << "FAIL report catalog line " << line << ": " << message << '\n';
    return 1;
}

int nibble(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

bool decode_hex(std::string_view encoded, std::string& decoded) {
    if ((encoded.size() & 1U) != 0U) {
        return false;
    }
    decoded.clear();
    decoded.reserve(encoded.size() / 2);
    for (std::size_t i = 0; i < encoded.size(); i += 2) {
        const int high = nibble(encoded[i]);
        const int low = nibble(encoded[i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        decoded.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

void strip_cr(std::string& line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
}

int validate_variation_table(const char* path, std::size_t& rows,
                             std::size_t& observed_rows, std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report variation cannot open fixture\n";
        return 1;
    }
    const std::string_view header = "state\tdecision_hex\tobserved\ttext_hex";
    constexpr std::array<std::string_view, 6> tokens = {
        "unknown", "very_low", "very_stable", "stable", "unstable", "very_unstable"};
    constexpr std::array<derived::EmotionalVariationState, 6> states = {
        derived::EmotionalVariationState::Unknown,
        derived::EmotionalVariationState::VeryLow,
        derived::EmotionalVariationState::VeryStable,
        derived::EmotionalVariationState::Stable,
        derived::EmotionalVariationState::Unstable,
        derived::EmotionalVariationState::VeryUnstable,
    };
    auto variation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report variation line " << line << ": " << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return variation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != header) {
        return variation_fail(1, "unexpected header");
    }
    std::size_t line_number = 1;
    rows = 0;
    observed_rows = 0;
    checks = 0;
    const report::EmotionalVariationTextEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 4> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return variation_fail(line_number, "expected four tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows >= tokens.size() || fields[0] != tokens[rows]) {
            return variation_fail(line_number, "rows must enumerate recovered states in order");
        }
        if (fields[2] != "true" && fields[2] != "false") {
            return variation_fail(line_number, "observed must be true or false");
        }
        const bool observed = fields[2] == "true";
        std::string decision;
        std::string text;
        if (!decode_hex(fields[1], decision) || !decode_hex(fields[3], text)) {
            return variation_fail(line_number, "invalid lowercase even-length hex");
        }
        const report::EmotionalVariationTextEntry* entry =
            report::emotional_variation_text_entry(states[rows]);
        if (entry == nullptr) {
            return variation_fail(line_number, "entry missing for a recovered state");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->state != states[rows]) {
            return variation_fail(line_number, "state mismatch");
        }
        ++checks;
        if (entry->decision != std::string_view(decision)) {
            return variation_fail(line_number, "decision UTF-8 mismatch");
        }
        ++checks;
        if (entry->has_observed_text != observed) {
            return variation_fail(line_number, "observed flag mismatch");
        }
        ++checks;
        if (entry->text != std::string_view(text)) {
            return variation_fail(line_number, "text UTF-8 mismatch");
        }
        ++checks;
        if (observed) {
            if (decision.empty() || text.empty()) {
                return variation_fail(line_number, "observed variation must carry decision and text");
            }
            ++observed_rows;
        } else if (!decision.empty() || !text.empty()) {
            return variation_fail(line_number, "unobserved variation must have empty views");
        }
        ++rows;
    }
    if (rows != tokens.size()) {
        return variation_fail(line_number, "wrong variation row count");
    }
    ++checks;
    if (report::emotional_variation_text_entry(states[0]) != first_entry) {
        return variation_fail(line_number, "static variation pointer is not stable");
    }
    ++checks;
    if (observed_rows != 5) {
        return variation_fail(line_number, "expected five observed variation rows");
    }
    ++checks;
    constexpr std::array<int, 5> outside = {-2147483647 - 1, -1, 6, 101, 2147483647};
    for (const int id : outside) {
        if (report::emotional_variation_text_entry(
                static_cast<derived::EmotionalVariationState>(id)) != nullptr) {
            return variation_fail(line_number, "out-of-range variation state did not return null");
        }
        ++checks;
    }
    return 0;
}

}  // namespace

int fail_psych(std::size_t line, const char* table, const char* message) {
    std::cerr << "FAIL report psych " << table << " line " << line << ": " << message << '\n';
    return 1;
}

std::vector<std::string_view> fields(std::string_view line) {
    std::vector<std::string_view> result;
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            result.push_back(line.substr(start));
            return result;
        }
        result.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

int validate_psych_title_table(const char* path, std::size_t& rows, std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report psych title cannot open fixture\n";
        return 1;
    }
    std::string line;
    std::size_t line_number = 0;
    if (!std::getline(input, line)) {
        return fail_psych(1, "title", "missing header");
    }
    ++line_number;
    strip_cr(line);
    if (line != "index\ttitle_hex") {
        return fail_psych(line_number, "title", "wrong header");
    }
    const report::PsychFactorTitleEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        const auto parts = fields(line);
        if (parts.size() != 2) {
            return fail_psych(line_number, "title", "expected two fields");
        }
        int index = -1;
        const auto parsed = std::from_chars(parts[0].data(), parts[0].data() + parts[0].size(), index);
        if (parsed.ec != std::errc() || parsed.ptr != parts[0].data() + parts[0].size()
            || parts[0].size() > 2 || index != static_cast<int>(rows)) {
            return fail_psych(line_number, "title", "non-canonical or out-of-order index");
        }
        ++checks;
        std::string decoded;
        if (!decode_hex(parts[1], decoded)) {
            return fail_psych(line_number, "title", "invalid lowercase hex");
        }
        const auto* entry = report::psych_factor_title_entry(index);
        if (entry == nullptr) {
            return fail_psych(line_number, "title", "missing static title entry");
        }
        ++checks;
        if (entry->factor_index != index) {
            return fail_psych(line_number, "title", "title entry index mismatch");
        }
        ++checks;
        if (entry->title != decoded) {
            return fail_psych(line_number, "title", "title UTF-8 mismatch");
        }
        ++checks;
        if (decoded.empty()) {
            return fail_psych(line_number, "title", "empty title");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        ++rows;
    }
    if (rows != report::psych_factor_title_entry_count) {
        return fail_psych(line_number, "title", "wrong title row count");
    }
    ++checks;
    if (report::psych_factor_title_entry(0) != first_entry) {
        return fail_psych(line_number, "title", "static title pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 6> outside = {-2147483647 - 1, -1, 12, 13, 101, 2147483647};
    for (const int index : outside) {
        if (report::psych_factor_title_entry(index) != nullptr) {
            return fail_psych(line_number, "title", "out-of-range title did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_psych_title_vectors=" << rows << " checks=" << checks
              << " title_rows=" << rows << '\n';
    return 0;
}

int validate_psych_judge_table(const char* path, std::size_t& rows,
                               std::size_t& observed_rows, std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report psych judge cannot open fixture\n";
        return 1;
    }
    std::string line;
    std::size_t line_number = 0;
    if (!std::getline(input, line)) {
        return fail_psych(1, "judge", "missing header");
    }
    ++line_number;
    strip_cr(line);
    if (line != "state\tobserved\ttext_hex") {
        return fail_psych(line_number, "judge", "wrong header");
    }
    constexpr std::array<derived::PsychFactorState, 4> order = {
        derived::PsychFactorState::Unknown, derived::PsychFactorState::Low,
        derived::PsychFactorState::Normal, derived::PsychFactorState::High,
    };
    constexpr std::array<std::string_view, 4> tokens = {"unknown", "low", "normal", "high"};
    const report::PsychFactorJudgeTextEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        const auto parts = fields(line);
        if (parts.size() != 3 || rows >= order.size()) {
            return fail_psych(line_number, "judge", "expected three fields and four rows");
        }
        if (parts[0] != tokens[rows]
            || (parts[1] != "0" && parts[1] != "1")) {
            return fail_psych(line_number, "judge", "wrong state order or observed flag");
        }
        const bool observed = parts[1] == "1";
        ++checks;
        std::string decoded;
        if (!decode_hex(parts[2], decoded)) {
            return fail_psych(line_number, "judge", "invalid lowercase hex");
        }
        const auto* entry = report::psych_factor_judge_text_entry(order[rows]);
        if (entry == nullptr) {
            return fail_psych(line_number, "judge", "missing static judge entry");
        }
        ++checks;
        if (entry->state != order[rows]) {
            return fail_psych(line_number, "judge", "judge entry state mismatch");
        }
        ++checks;
        if (entry->has_observed_text != observed) {
            return fail_psych(line_number, "judge", "observed flag mismatch");
        }
        ++checks;
        if (entry->text != decoded) {
            return fail_psych(line_number, "judge", "judge UTF-8 mismatch");
        }
        ++checks;
        if (observed) {
            if (decoded.empty()) {
                return fail_psych(line_number, "judge", "observed judge is empty");
            }
            ++observed_rows;
        } else if (!decoded.empty()) {
            return fail_psych(line_number, "judge", "unknown judge must not carry invented text");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        ++rows;
    }
    if (rows != report::psych_factor_judge_text_entry_count) {
        return fail_psych(line_number, "judge", "wrong judge row count");
    }
    ++checks;
    if (report::psych_factor_judge_text_entry(order[0]) != first_entry) {
        return fail_psych(line_number, "judge", "static judge pointer is not stable");
    }
    ++checks;
    if (observed_rows != 3) {
        return fail_psych(line_number, "judge", "expected three observed judge rows");
    }
    ++checks;
    constexpr std::array<int, 5> outside = {-1, 4, 5, 101, 2147483647};
    for (const int raw : outside) {
        const auto candidate = static_cast<derived::PsychFactorState>(raw);
        if (report::psych_factor_judge_text_entry(candidate) != nullptr) {
            return fail_psych(line_number, "judge", "invalid enumerator did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_psych_judge_vectors=" << rows << " checks=" << checks
              << " judge_rows=" << rows << " observed_judge_rows=" << observed_rows << '\n';
    return 0;
}

int fail_status(std::size_t line, const char* table, const char* message) {
    std::cerr << "FAIL report status " << table << " line " << line << ": "
              << message << '\n';
    return 1;
}

template <typename Enum, typename Entry, std::size_t N, typename Accessor>
int validate_status_table(const char* path, const char* table,
                          const std::array<Enum, N>& order,
                          const std::array<std::string_view, N>& tokens,
                          Accessor accessor, std::size_t expected_observed,
                          std::size_t& rows, std::size_t& observed_rows,
                          std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return fail_status(0, table, "cannot open fixture");
    }
    std::string line;
    std::size_t line_number = 0;
    if (!std::getline(input, line)) {
        return fail_status(1, table, "missing header");
    }
    ++line_number;
    strip_cr(line);
    if (line != "state\tobserved\ttext_hex") {
        return fail_status(line_number, table, "wrong header");
    }
    const Entry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        const auto parts = fields(line);
        if (parts.size() != 3 || rows >= order.size()) {
            return fail_status(line_number, table,
                               "expected three fields and a fixed number of rows");
        }
        if (parts[0] != tokens[rows] || (parts[1] != "0" && parts[1] != "1")) {
            return fail_status(line_number, table,
                               "wrong state order or observed flag");
        }
        const bool observed = parts[1] == "1";
        ++checks;
        std::string decoded;
        if (!decode_hex(parts[2], decoded)) {
            return fail_status(line_number, table, "invalid lowercase hex");
        }
        const auto* entry = accessor(order[rows]);
        if (entry == nullptr) {
            return fail_status(line_number, table, "missing static label entry");
        }
        ++checks;
        if (entry->state != order[rows]) {
            return fail_status(line_number, table, "entry state mismatch");
        }
        ++checks;
        if (entry->has_observed_text != observed) {
            return fail_status(line_number, table, "observed flag mismatch");
        }
        ++checks;
        if (entry->text != decoded) {
            return fail_status(line_number, table, "label UTF-8 mismatch");
        }
        ++checks;
        if (observed) {
            if (decoded.empty()) {
                return fail_status(line_number, table, "observed label is empty");
            }
            ++observed_rows;
        } else if (!decoded.empty()) {
            return fail_status(line_number, table,
                               "unobserved state must not carry invented text");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        ++rows;
    }
    if (rows != N) {
        return fail_status(line_number, table, "wrong label row count");
    }
    ++checks;
    if (accessor(order[0]) != first_entry) {
        return fail_status(line_number, table, "static label pointer is not stable");
    }
    ++checks;
    if (observed_rows != expected_observed) {
        return fail_status(line_number, table, "wrong observed label count");
    }
    ++checks;
    constexpr std::array<int, 5> outside = {
        -2147483647 - 1, -1, 5, 101, 2147483647,
    };
    for (const int raw : outside) {
        if (accessor(static_cast<Enum>(raw)) != nullptr) {
            return fail_status(line_number, table,
                               "invalid enumerator did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_status_vectors=" << rows << " checks=" << checks
              << " table=" << table << " rows=" << rows
              << " observed_rows=" << observed_rows << '\n';
    return 0;
}

int validate_state_metadata_table(const char* path, std::size_t& rows,
                                  std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report state metadata cannot open fixture\n";
        return 1;
    }
    auto metadata_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report state metadata line " << line << ": " << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return metadata_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "axis\ttitle_hex\tminimum\tmaximum\tbalance_maximum") {
        return metadata_fail(1, "unexpected header");
    }
    constexpr std::array<std::string_view, 2> tokens = {"pleasure", "stability"};
    constexpr std::array<report::StateOfMindPleasureAxis, 2> axes = {
        report::StateOfMindPleasureAxis::Pleasure,
        report::StateOfMindPleasureAxis::Stability,
    };
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::StateOfMindPleasureMetadataEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 5> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return metadata_fail(line_number, "expected five tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows >= tokens.size() || fields[0] != tokens[rows]) {
            return metadata_fail(line_number, "rows must enumerate the two axes in order");
        }
        std::array<int, 3> numbers{};
        for (std::size_t i = 0; i < numbers.size(); ++i) {
            const std::string_view field = fields[i + 2];
            const auto parsed = std::from_chars(field.data(), field.data() + field.size(), numbers[i]);
            if (field.empty() || parsed.ec != std::errc{} || parsed.ptr != field.data() + field.size()) {
                return metadata_fail(line_number, "invalid canonical axis integer");
            }
        }
        std::string title;
        if (!decode_hex(fields[1], title)) {
            return metadata_fail(line_number, "invalid lowercase even-length title hex");
        }
        const auto* entry = report::state_of_mind_pleasure_metadata_entry(axes[rows]);
        if (entry == nullptr) {
            return metadata_fail(line_number, "metadata returned null for an in-range axis");
        }
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->axis != axes[rows]) {
            return metadata_fail(line_number, "axis mismatch");
        }
        ++checks;
        if (entry->title != std::string_view(title)) {
            return metadata_fail(line_number, "title UTF-8 mismatch");
        }
        ++checks;
        if (entry->minimum != numbers[0]) {
            return metadata_fail(line_number, "minimum mismatch");
        }
        ++checks;
        if (entry->maximum != numbers[1]) {
            return metadata_fail(line_number, "maximum mismatch");
        }
        ++checks;
        if (entry->balance_maximum != numbers[2]) {
            return metadata_fail(line_number, "balance maximum mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::state_of_mind_pleasure_metadata_entry_count) {
        return metadata_fail(line_number, "wrong state metadata row count");
    }
    if (report::state_of_mind_pleasure_metadata_entry(report::StateOfMindPleasureAxis::Pleasure) != first_entry) {
        return metadata_fail(line_number, "static state metadata pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 5> outside = {-2147483647 - 1, -1, 2, 99, 2147483647};
    for (const int value : outside) {
        if (report::state_of_mind_pleasure_metadata_entry(
                static_cast<report::StateOfMindPleasureAxis>(value)) != nullptr) {
            return metadata_fail(line_number, "invalid axis enumerator did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_state_metadata_vectors=" << rows
              << " checks=" << checks << " state_metadata_rows=" << rows << '\n';
    return 0;
}

int validate_explanation_table(const char* path, std::size_t& rows,
                               std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report explanation cannot open fixture\n";
        return 1;
    }
    auto explanation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report explanation line " << line << ": " << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return explanation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "title_hex\ttext_hex") {
        return explanation_fail(1, "unexpected header");
    }
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::MindDistributionExplanationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos || line.find('\t', tab + 1) != std::string::npos) {
            return explanation_fail(line_number, "expected two tab-separated fields");
        }
        if (rows >= report::mind_distribution_explanation_entry_count) {
            return explanation_fail(line_number, "too many explanation rows");
        }
        std::string title;
        std::string text;
        if (!decode_hex(std::string_view(line).substr(0, tab), title) ||
            !decode_hex(std::string_view(line).substr(tab + 1), text)) {
            return explanation_fail(line_number, "invalid lowercase even-length hex");
        }
        const auto* entry = report::mind_distribution_explanation_entry(rows);
        if (entry == nullptr) {
            return explanation_fail(line_number, "explanation returned null for index zero");
        }
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->title != std::string_view(title)) {
            return explanation_fail(line_number, "title UTF-8 mismatch");
        }
        ++checks;
        if (entry->text != std::string_view(text)) {
            return explanation_fail(line_number, "text UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::mind_distribution_explanation_entry_count) {
        return explanation_fail(line_number, "wrong explanation row count");
    }
    if (report::mind_distribution_explanation_entry(0) != first_entry) {
        return explanation_fail(line_number, "static explanation pointer is not stable");
    }
    ++checks;
    for (const std::size_t index : {std::size_t{1}, std::size_t{2}, std::size_t{1000000}}) {
        if (report::mind_distribution_explanation_entry(index) != nullptr) {
            return explanation_fail(line_number, "out-of-range explanation index did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_explanation_vectors=" << rows
              << " checks=" << checks << " explanation_rows=" << rows << '\n';
    return 0;
}

int validate_brain_fatigue_curve_annotation_table(const char* path, std::size_t& rows,
                                                   std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report fatigue curve annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report fatigue curve annotation line " << line << ": "
                  << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "curve\telement\tx_title_hex\ty_title_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::array<std::string_view, 2> tokens = {
        "def_brain_curve", "def_energy_curve",
    };
    constexpr std::array<report::BrainFatigueCurveAnnotationKind, 2> kinds = {
        report::BrainFatigueCurveAnnotationKind::DefBrainCurve,
        report::BrainFatigueCurveAnnotationKind::DefEnergyCurve,
    };
    constexpr std::array<std::string_view, 2> elements = {
        "DefBrainCurve", "DefEnergyCurve",
    };
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::BrainFatigueCurveAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 4> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return annotation_fail(line_number, "expected four tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows >= tokens.size() || fields[0] != tokens[rows]) {
            return annotation_fail(line_number, "rows must enumerate the two curves in order");
        }
        if (fields[1] != elements[rows]) {
            return annotation_fail(line_number, "element mismatch");
        }
        std::string x_title;
        std::string y_title;
        if (!decode_hex(fields[2], x_title) || !decode_hex(fields[3], y_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        const auto* entry = report::brain_fatigue_curve_annotation_entry(kinds[rows]);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range kind");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->kind != kinds[rows]) {
            return annotation_fail(line_number, "kind mismatch");
        }
        ++checks;
        if (entry->element != std::string_view(elements[rows])) {
            return annotation_fail(line_number, "element mismatch");
        }
        ++checks;
        if (entry->x_title != std::string_view(x_title)) {
            return annotation_fail(line_number, "x title UTF-8 mismatch");
        }
        ++checks;
        if (entry->y_title != std::string_view(y_title)) {
            return annotation_fail(line_number, "y title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::brain_fatigue_curve_annotation_entry_count) {
        return annotation_fail(line_number, "wrong curve annotation row count");
    }
    if (report::brain_fatigue_curve_annotation_entry(
            report::BrainFatigueCurveAnnotationKind::DefBrainCurve) != first_entry) {
        return annotation_fail(line_number, "static curve annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 5> outside = {-2147483647 - 1, -1, 2, 99, 2147483647};
    for (const int value : outside) {
        if (report::brain_fatigue_curve_annotation_entry(
                static_cast<report::BrainFatigueCurveAnnotationKind>(value)) != nullptr) {
            return annotation_fail(line_number, "invalid curve kind did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_fatigue_curve_vectors=" << rows
              << " checks=" << checks << " curve_annotation_rows=" << rows << '\n';
    return 0;
}

int validate_ie_change_curve_annotation_table(const char* path, std::size_t& rows,
                                               std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report IE change curve annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report IE change curve annotation line " << line << ": "
                  << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "curve\telement\ttitle_hex\tx_title_hex\ty_title_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::array<std::string_view, 2> tokens = {
        "e_curve", "i_curve",
    };
    constexpr std::array<report::IEChangeCurveAnnotationKind, 2> kinds = {
        report::IEChangeCurveAnnotationKind::ECurve,
        report::IEChangeCurveAnnotationKind::ICurve,
    };
    constexpr std::array<std::string_view, 2> elements = {
        "E_Curve", "I_Curve",
    };
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::IEChangeCurveAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 5> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return annotation_fail(line_number, "expected five tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows >= tokens.size() || fields[0] != tokens[rows]) {
            return annotation_fail(line_number, "rows must enumerate the two curves in order");
        }
        if (fields[1] != elements[rows]) {
            return annotation_fail(line_number, "element mismatch");
        }
        std::string title;
        std::string x_title;
        std::string y_title;
        if (!decode_hex(fields[2], title) || !decode_hex(fields[3], x_title)
            || !decode_hex(fields[4], y_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        const auto* entry = report::ie_change_curve_annotation_entry(kinds[rows]);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range kind");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->kind != kinds[rows]) {
            return annotation_fail(line_number, "kind mismatch");
        }
        ++checks;
        if (entry->element != std::string_view(elements[rows])) {
            return annotation_fail(line_number, "element mismatch");
        }
        ++checks;
        if (entry->title != std::string_view(title)) {
            return annotation_fail(line_number, "title UTF-8 mismatch");
        }
        ++checks;
        if (entry->x_title != std::string_view(x_title)) {
            return annotation_fail(line_number, "x title UTF-8 mismatch");
        }
        ++checks;
        if (entry->y_title != std::string_view(y_title)) {
            return annotation_fail(line_number, "y title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::ie_change_curve_annotation_entry_count) {
        return annotation_fail(line_number, "wrong curve annotation row count");
    }
    if (report::ie_change_curve_annotation_entry(
            report::IEChangeCurveAnnotationKind::ECurve) != first_entry) {
        return annotation_fail(line_number, "static curve annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 5> outside = {-2147483647 - 1, -1, 2, 99, 2147483647};
    for (const int value : outside) {
        if (report::ie_change_curve_annotation_entry(
                static_cast<report::IEChangeCurveAnnotationKind>(value)) != nullptr) {
            return annotation_fail(line_number, "invalid curve kind did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_ie_change_curve_vectors=" << rows
              << " checks=" << checks << " curve_annotation_rows=" << rows << '\n';
    return 0;
}

int validate_ie_correlation_annotation_table(const char* path, std::size_t& rows,
                                              std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report IE correlation annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report IE correlation annotation line " << line << ": "
                  << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "section_title_hex\taverage_element\taverage_title_hex"
                 "\tcurve_element\tcurve_x_title_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::string_view average_element = "average";
    constexpr std::string_view curve_element = "Curve";
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::IECorrelationAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 5> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return annotation_fail(line_number, "expected five tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows != 0) {
            return annotation_fail(line_number, "expected exactly one annotation row");
        }
        if (fields[1] != average_element || fields[3] != curve_element) {
            return annotation_fail(line_number, "element name mismatch");
        }
        std::string section_title;
        std::string average_title;
        std::string curve_x_title;
        if (!decode_hex(fields[0], section_title) || !decode_hex(fields[2], average_title)
            || !decode_hex(fields[4], curve_x_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        const auto* entry = report::ie_correlation_annotation_entry(rows);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range index");
        }
        ++checks;
        first_entry = entry;
        if (entry->section_title != std::string_view(section_title)) {
            return annotation_fail(line_number, "section title UTF-8 mismatch");
        }
        ++checks;
        if (entry->average_element != std::string_view(fields[1])) {
            return annotation_fail(line_number, "average element mismatch");
        }
        ++checks;
        if (entry->average_title != std::string_view(average_title)) {
            return annotation_fail(line_number, "average title UTF-8 mismatch");
        }
        ++checks;
        if (entry->curve_element != std::string_view(fields[3])) {
            return annotation_fail(line_number, "curve element mismatch");
        }
        ++checks;
        if (entry->curve_x_title != std::string_view(curve_x_title)) {
            return annotation_fail(line_number, "curve x title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::ie_correlation_annotation_entry_count) {
        return annotation_fail(line_number, "wrong correlation annotation row count");
    }
    if (report::ie_correlation_annotation_entry(0) != first_entry) {
        return annotation_fail(line_number, "static correlation annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<std::size_t, 4> outside = {
        1, 2, 99, static_cast<std::size_t>(-1),
    };
    for (const std::size_t value : outside) {
        if (report::ie_correlation_annotation_entry(value) != nullptr) {
            return annotation_fail(line_number, "invalid annotation index did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_ie_correlation_annotation_vectors=" << rows
              << " checks=" << checks << " annotation_fields=5" << '\n';
    return 0;
}

int validate_def_curve_annotation_table(const char* path, std::size_t& rows,
                                        std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report DefCurve annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report DefCurve annotation line " << line << ": "
                  << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "kind\tsection_element\tcurve_element\tx_title_hex\ty_title_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::array<std::string_view, 2> tokens = {
        "vitality", "concentration",
    };
    constexpr std::array<report::DefCurveAnnotationKind, 2> kinds = {
        report::DefCurveAnnotationKind::Vitality,
        report::DefCurveAnnotationKind::Concentration,
    };
    constexpr std::array<std::string_view, 2> sections = {
        "Vitality", "Concentration",
    };
    constexpr std::array<std::string_view, 2> x_titles = {
        "\xE6\xB4\xBB\xE5\x8A\x9B\xE5\xBA\xA6",
        "\xE6\xB3\xA8\xE6\x84\x8F\xE5\x8A\x9B",
    };
    constexpr std::string_view curve_element = "DefCurve";
    constexpr std::string_view y_title = "%";
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::DefCurveAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 5> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return annotation_fail(line_number, "expected five tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows >= tokens.size() || fields[0] != tokens[rows] ||
            fields[1] != sections[rows]) {
            return annotation_fail(line_number, "rows must enumerate vitality, concentration in order");
        }
        if (fields[2] != curve_element) {
            return annotation_fail(line_number, "curve element mismatch");
        }
        std::string x_title;
        std::string decoded_y_title;
        if (!decode_hex(fields[3], x_title) || !decode_hex(fields[4], decoded_y_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        const auto* entry = report::def_curve_annotation_entry(kinds[rows]);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range kind");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->kind != kinds[rows]) {
            return annotation_fail(line_number, "kind mismatch");
        }
        ++checks;
        if (entry->section_element != std::string_view(sections[rows])) {
            return annotation_fail(line_number, "section element mismatch");
        }
        ++checks;
        if (entry->curve_element != std::string_view(fields[2])) {
            return annotation_fail(line_number, "entry curve element mismatch");
        }
        ++checks;
        if (entry->x_title != std::string_view(x_title) ||
            entry->x_title != std::string_view(x_titles[rows])) {
            return annotation_fail(line_number, "x title UTF-8 mismatch");
        }
        ++checks;
        if (entry->y_title != std::string_view(decoded_y_title) ||
            entry->y_title != y_title) {
            return annotation_fail(line_number, "y title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::def_curve_annotation_entry_count) {
        return annotation_fail(line_number, "wrong DefCurve annotation row count");
    }
    if (report::def_curve_annotation_entry(
            report::DefCurveAnnotationKind::Vitality) != first_entry) {
        return annotation_fail(line_number, "static DefCurve annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 5> outside = {-2147483647 - 1, -1, 2, 99, 2147483647};
    for (const int value : outside) {
        if (report::def_curve_annotation_entry(
                static_cast<report::DefCurveAnnotationKind>(value)) != nullptr) {
            return annotation_fail(line_number, "invalid DefCurve kind did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_def_curve_vectors=" << rows
              << " checks=" << checks << " annotation_fields=5" << '\n';
    return 0;
}

int validate_brain_fatigue_field_annotation_table(const char* path,
                                                    std::size_t& rows,
                                                    std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report BrainFatigue field annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report BrainFatigue field annotation line " << line
                  << ": " << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "kind\telement\ttitle_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::array<std::string_view, 4> tokens = {
        "state", "level", "information", "energy",
    };
    constexpr std::array<report::BrainFatigueFieldAnnotationKind, 4> kinds = {
        report::BrainFatigueFieldAnnotationKind::State,
        report::BrainFatigueFieldAnnotationKind::Level,
        report::BrainFatigueFieldAnnotationKind::Information,
        report::BrainFatigueFieldAnnotationKind::Energy,
    };
    constexpr std::array<std::string_view, 4> elements = {
        "State", "Level", "Information", "Energy",
    };
    constexpr std::array<std::string_view, 4> titles = {
        "\xE8\x84\x91\xE7\x96\xB2\xE5\x8A\xB3\xE7\x8A\xB6\xE6\x80\x81",
        "\xE8\x84\x91\xE7\x96\xB2\xE5\x8A\xB3\xE5\xBA\xA6",
        "\xE6\x83\x85\xE7\xBB\xAA",
        "\xE8\x83\xBD\xE9\x87\x8F",
    };
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::BrainFatigueFieldAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 3> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return annotation_fail(line_number, "expected three tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows >= tokens.size() || fields[0] != tokens[rows] ||
            fields[1] != elements[rows]) {
            return annotation_fail(line_number,
                                   "rows must enumerate state, level, information, energy in order");
        }
        std::string decoded_title;
        if (!decode_hex(fields[2], decoded_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        const auto* entry = report::brain_fatigue_field_annotation_entry(kinds[rows]);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range kind");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->kind != kinds[rows]) {
            return annotation_fail(line_number, "kind mismatch");
        }
        ++checks;
        if (entry->element != elements[rows] || entry->element != std::string_view(fields[1])) {
            return annotation_fail(line_number, "element mismatch");
        }
        ++checks;
        if (entry->title != std::string_view(decoded_title) ||
            entry->title != titles[rows]) {
            return annotation_fail(line_number, "title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::brain_fatigue_field_annotation_entry_count) {
        return annotation_fail(line_number, "wrong BrainFatigue field annotation row count");
    }
    if (report::brain_fatigue_field_annotation_entry(
            report::BrainFatigueFieldAnnotationKind::State) != first_entry) {
        return annotation_fail(line_number, "static field annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 6> outside = {
        -2147483647 - 1, -1, 4, 5, 99, 2147483647,
    };
    for (const int value : outside) {
        if (report::brain_fatigue_field_annotation_entry(
                static_cast<report::BrainFatigueFieldAnnotationKind>(value)) != nullptr) {
            return annotation_fail(line_number, "invalid BrainFatigue field kind did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_fatigue_field_vectors=" << rows
              << " checks=" << checks << " annotation_fields=" << rows << '\n';
    return 0;
}

int validate_mind_distribution_heading_annotation_table(const char* path,
                                                        std::size_t& rows,
                                                        std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report MindDistribution heading annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report MindDistribution heading annotation line " << line
                  << ": " << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "kind\telement\ttitle_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::array<std::string_view, 3> tokens = {
        "section", "distribution_curve", "base_curve",
    };
    constexpr std::array<report::MindDistributionHeadingAnnotationKind, 3> kinds = {
        report::MindDistributionHeadingAnnotationKind::Section,
        report::MindDistributionHeadingAnnotationKind::DistributionCurve,
        report::MindDistributionHeadingAnnotationKind::BaseCurve,
    };
    constexpr std::array<std::string_view, 3> elements = {
        "MindDistribution", "DistributionCurve", "BaseCurve",
    };
    constexpr std::array<std::string_view, 3> titles = {
        "\xE5\xBF\x83\xE6\x80\x81\xE5\x88\x86\xE5\xB8\x83",
        "\xE5\xBF\x83\xE6\x80\x81\xE5\x88\x86\xE5\xB8\x83\xE6\x9B\xB2\xE7\xBA\xBF",
        "\xE5\x9F\xBA\xE5\x87\x86\xE6\x9B\xB2\xE7\xBA\xBF",
    };
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::MindDistributionHeadingAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 3> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return annotation_fail(line_number, "expected three tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows >= tokens.size() || fields[0] != tokens[rows] ||
            fields[1] != elements[rows]) {
            return annotation_fail(
                line_number, "rows must enumerate section, distribution_curve, base_curve in order");
        }
        std::string decoded_title;
        if (!decode_hex(fields[2], decoded_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        const auto* entry = report::mind_distribution_heading_annotation_entry(kinds[rows]);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range kind");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->kind != kinds[rows]) {
            return annotation_fail(line_number, "kind mismatch");
        }
        ++checks;
        if (entry->element != elements[rows] || entry->element != std::string_view(fields[1])) {
            return annotation_fail(line_number, "element mismatch");
        }
        ++checks;
        if (entry->title != std::string_view(decoded_title) ||
            entry->title != titles[rows]) {
            return annotation_fail(line_number, "title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::mind_distribution_heading_annotation_entry_count) {
        return annotation_fail(line_number, "wrong MindDistribution heading annotation row count");
    }
    if (report::mind_distribution_heading_annotation_entry(
            report::MindDistributionHeadingAnnotationKind::Section) != first_entry) {
        return annotation_fail(line_number, "static heading annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 6> outside = {
        -2147483647 - 1, -1, 3, 4, 99, 2147483647,
    };
    for (const int value : outside) {
        if (report::mind_distribution_heading_annotation_entry(
                static_cast<report::MindDistributionHeadingAnnotationKind>(value)) != nullptr) {
            return annotation_fail(
                line_number, "invalid MindDistribution heading kind did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_mind_distribution_heading_vectors=" << rows
              << " checks=" << checks << " heading_annotations=" << rows << '\n';
    return 0;
}

int validate_state_of_mind_heading_annotation_table(const char* path,
                                                    std::size_t& rows,
                                                    std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report StateOfMind heading annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report StateOfMind heading annotation line " << line
                  << ": " << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "element\ttitle_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::string_view expected_element = "StateOfMind";
    constexpr std::string_view expected_title =
        "\xE7\xB2\xBE\xE7\xA5\x9E\xE7\x8A\xB6\xE6\x80\x81";
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::StateOfMindHeadingAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos || line.find('\t', tab + 1) != std::string::npos) {
            return annotation_fail(line_number, "expected two tab-separated fields");
        }
        const std::string_view element = std::string_view(line).substr(0, tab);
        const std::string_view title_hex = std::string_view(line).substr(tab + 1);
        if (rows >= report::state_of_mind_heading_annotation_entry_count) {
            return annotation_fail(line_number, "too many heading annotation rows");
        }
        const auto* entry = report::state_of_mind_heading_annotation_entry(rows);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range index");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->element != expected_element || entry->element != element) {
            return annotation_fail(line_number, "element mismatch");
        }
        ++checks;
        std::string decoded_title;
        if (!decode_hex(title_hex, decoded_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        if (entry->title != expected_title || entry->title != std::string_view(decoded_title)) {
            return annotation_fail(line_number, "title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::state_of_mind_heading_annotation_entry_count) {
        return annotation_fail(line_number, "wrong StateOfMind heading annotation row count");
    }
    if (report::state_of_mind_heading_annotation_entry(0) != first_entry) {
        return annotation_fail(line_number, "static heading annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<std::size_t, 5> outside = {
        1, 2, 99, 2147483647, static_cast<std::size_t>(-1),
    };
    for (const std::size_t value : outside) {
        if (report::state_of_mind_heading_annotation_entry(value) != nullptr) {
            return annotation_fail(
                line_number, "invalid StateOfMind heading index did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_state_of_mind_heading_vectors=" << rows
              << " checks=" << checks << " heading_annotations=" << rows << '\n';
    return 0;
}

int validate_vitality_concentration_heading_annotation_table(
    const char* path, std::size_t& rows, std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report vitality concentration heading annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report vitality concentration heading annotation line " << line
                  << ": " << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "kind\telement\ttitle_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::array<std::string_view, 2> tokens = {
        "vitality", "concentration",
    };
    constexpr std::array<report::VitalityConcentrationHeadingAnnotationKind, 2> kinds = {
        report::VitalityConcentrationHeadingAnnotationKind::Vitality,
        report::VitalityConcentrationHeadingAnnotationKind::Concentration,
    };
    constexpr std::array<std::string_view, 2> elements = {
        "Vitality", "Concentration",
    };
    constexpr std::array<std::string_view, 2> titles = {
        "\xE6\xB4\xBB\xE5\x8A\x9B\xE5\xBA\xA6",
        "\xE6\xB3\xA8\xE6\x84\x8F\xE5\x8A\x9B",
    };
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::VitalityConcentrationHeadingAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 3> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return annotation_fail(line_number, "expected three tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }
        if (rows >= tokens.size() || fields[0] != tokens[rows]) {
            return annotation_fail(line_number, "rows must enumerate vitality and concentration in order");
        }
        if (fields[1] != elements[rows]) {
            return annotation_fail(line_number, "element mismatch");
        }
        std::string decoded_title;
        if (!decode_hex(fields[2], decoded_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        const auto* entry =
            report::vitality_concentration_heading_annotation_entry(kinds[rows]);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range kind");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->kind != kinds[rows]) {
            return annotation_fail(line_number, "kind mismatch");
        }
        ++checks;
        if (entry->element != elements[rows] || entry->element != fields[1]) {
            return annotation_fail(line_number, "element mismatch");
        }
        ++checks;
        if (entry->title != titles[rows] || entry->title != std::string_view(decoded_title)) {
            return annotation_fail(line_number, "title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::vitality_concentration_heading_annotation_entry_count) {
        return annotation_fail(line_number, "wrong heading annotation row count");
    }
    if (report::vitality_concentration_heading_annotation_entry(
            report::VitalityConcentrationHeadingAnnotationKind::Vitality) != first_entry) {
        return annotation_fail(line_number, "static heading annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 5> outside = {-2147483647 - 1, -1, 2, 99, 2147483647};
    for (const int value : outside) {
        if (report::vitality_concentration_heading_annotation_entry(
                static_cast<report::VitalityConcentrationHeadingAnnotationKind>(value)) != nullptr) {
            return annotation_fail(line_number, "invalid heading annotation kind did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_scalar_heading_vectors=" << rows
              << " checks=" << checks << " scalar_heading_rows=" << rows << '\n';
    return 0;
}

int validate_ie_change_comment_annotation_table(const char* path,
                                                std::size_t& rows,
                                                std::size_t& checks) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report IE change comment annotation cannot open fixture\n";
        return 1;
    }
    auto annotation_fail = [](std::size_t line, const char* message) {
        std::cerr << "FAIL report IE change comment annotation line " << line
                  << ": " << message << '\n';
        return 1;
    };
    std::string line;
    if (!std::getline(input, line)) {
        return annotation_fail(0, "missing header");
    }
    strip_cr(line);
    if (line != "element\ttitle_hex") {
        return annotation_fail(1, "unexpected header");
    }
    constexpr std::string_view expected_element = "Comment";
    constexpr std::string_view expected_title = "\xE5\xA4\x87\xE6\xB3\xA8";
    std::size_t line_number = 1;
    rows = 0;
    checks = 0;
    const report::IEChangeCommentAnnotationEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos || line.find('\t', tab + 1) != std::string::npos) {
            return annotation_fail(line_number, "expected two tab-separated fields");
        }
        const std::string_view element = std::string_view(line).substr(0, tab);
        const std::string_view title_hex = std::string_view(line).substr(tab + 1);
        if (rows >= report::ie_change_comment_annotation_entry_count) {
            return annotation_fail(line_number, "too many comment annotation rows");
        }
        const auto* entry = report::ie_change_comment_annotation_entry(rows);
        if (entry == nullptr) {
            return annotation_fail(line_number, "annotation returned null for an in-range index");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->element != expected_element || entry->element != element) {
            return annotation_fail(line_number, "element mismatch");
        }
        ++checks;
        std::string decoded_title;
        if (!decode_hex(title_hex, decoded_title)) {
            return annotation_fail(line_number, "invalid lowercase even-length title hex");
        }
        if (entry->title != expected_title || entry->title != std::string_view(decoded_title)) {
            return annotation_fail(line_number, "title UTF-8 mismatch");
        }
        ++checks;
        ++rows;
    }
    if (rows != report::ie_change_comment_annotation_entry_count) {
        return annotation_fail(line_number, "wrong IE change comment annotation row count");
    }
    if (report::ie_change_comment_annotation_entry(0) != first_entry) {
        return annotation_fail(line_number, "static comment annotation pointer is not stable");
    }
    ++checks;
    constexpr std::array<std::size_t, 5> outside = {
        1, 2, 99, 2147483647, static_cast<std::size_t>(-1),
    };
    for (const std::size_t value : outside) {
        if (report::ie_change_comment_annotation_entry(value) != nullptr) {
            return annotation_fail(line_number, "invalid IE change comment index did not return null");
        }
        ++checks;
    }
    std::cout << "PASS report_ie_change_comment_vectors=" << rows
              << " checks=" << checks << " comment_annotations=" << rows << '\n';
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2 || argc > 19) {
        std::cerr << "usage: validate_report_text native_examination_report_text.tsv"
                     " [native_emotional_variation_text.tsv]"
                     " [native_psych_factor_titles.tsv native_psych_factor_judges.tsv]"
                     " [native_brain_fatigue_state_text.tsv"
                     " native_vitality_state_text.tsv native_concentration_state_text.tsv]"
                     " [native_state_of_mind_metadata.tsv"
                     " native_mind_distribution_explanation.tsv]"
                     " [native_brain_fatigue_curve_annotations.tsv]"
                     " [native_ie_change_curve_annotations.tsv]"
                     " [native_ie_correlation_annotations.tsv]"
                     " [native_def_curve_annotations.tsv]"
                     " [native_brain_fatigue_field_annotations.tsv]"
                     " [native_mind_distribution_heading_annotations.tsv]"
                     " [native_state_of_mind_heading_annotations.tsv]"
                     " [native_vitality_concentration_heading_annotations.tsv]"
                     " [native_ie_change_comment_annotations.tsv]\n";
        return 2;
    }
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) {
        std::cerr << "FAIL report catalog cannot open fixture\n";
        return 1;
    }
    const std::string_view header = "class_id\tname_hex\tgroup_hex\tobserved\tdescription_hex\tsuggestion_hex";
    std::string line;
    if (!std::getline(input, line)) {
        return fail(0, "missing header");
    }
    strip_cr(line);
    if (line != header) {
        return fail(1, "unexpected header");
    }

    std::size_t line_number = 1;
    std::size_t rows = 0;
    std::size_t observed_rows = 0;
    std::size_t checks = 0;
    const report::ExaminationCatalogEntry* first_entry = nullptr;
    while (std::getline(input, line)) {
        ++line_number;
        strip_cr(line);
        std::array<std::string_view, 6> fields{};
        std::size_t start = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const std::size_t tab = line.find('\t', start);
            if ((i + 1 < fields.size() && tab == std::string::npos) ||
                (i + 1 == fields.size() && tab != std::string::npos)) {
                return fail(line_number, "expected six tab-separated fields");
            }
            fields[i] = std::string_view(line).substr(start, tab - start);
            start = tab + 1;
        }

        int class_id = -1;
        const auto parsed = std::from_chars(fields[0].data(), fields[0].data() + fields[0].size(), class_id);
        if (parsed.ec != std::errc{} || parsed.ptr != fields[0].data() + fields[0].size()) {
            return fail(line_number, "non-canonical class_id");
        }
        if (rows >= report::examination_catalog_entry_count || class_id != static_cast<int>(rows)) {
            return fail(line_number, "rows must enumerate the catalog in order");
        }
        ++checks;
        if (fields[3] != "true" && fields[3] != "false") {
            return fail(line_number, "observed must be true or false");
        }
        const bool observed = fields[3] == "true";
        std::string name;
        std::string group;
        std::string description;
        std::string suggestion;
        if (!decode_hex(fields[1], name) || !decode_hex(fields[2], group) ||
            !decode_hex(fields[4], description) || !decode_hex(fields[5], suggestion)) {
            return fail(line_number, "invalid lowercase even-length hex");
        }

        const report::ExaminationCatalogEntry* entry = report::examination_catalog_entry(class_id);
        if (entry == nullptr) {
            return fail(line_number, "catalog returned null for an in-range id");
        }
        ++checks;
        if (rows == 0) {
            first_entry = entry;
        }
        if (entry->class_id != class_id) {
            return fail(line_number, "class_id mismatch");
        }
        ++checks;
        if (entry->name != std::string_view(name)) {
            return fail(line_number, "name UTF-8 mismatch");
        }
        ++checks;
        if (entry->group != std::string_view(group)) {
            return fail(line_number, "group UTF-8 mismatch");
        }
        ++checks;
        if (entry->has_observed_text != observed) {
            return fail(line_number, "observed flag mismatch");
        }
        ++checks;
        if (entry->description != std::string_view(description)) {
            return fail(line_number, "description UTF-8 mismatch");
        }
        ++checks;
        if (entry->suggestion != std::string_view(suggestion)) {
            return fail(line_number, "suggestion UTF-8 mismatch");
        }
        ++checks;
        if (observed) {
            if (description.empty() || suggestion.empty()) {
                return fail(line_number, "observed text must be nonempty");
            }
            ++observed_rows;
        } else if (!description.empty() || !suggestion.empty()) {
            return fail(line_number, "unobserved class must not carry invented text");
        }
        ++rows;
    }
    if (rows != report::examination_catalog_entry_count) {
        return fail(line_number, "wrong catalog row count");
    }
    ++checks;
    if (report::examination_catalog_entry(0) != first_entry) {
        return fail(line_number, "static catalog pointer is not stable");
    }
    ++checks;
    constexpr std::array<int, 6> outside = {-2147483647 - 1, -101, -1, 11, 12, 2147483647};
    for (const int id : outside) {
        if (report::examination_catalog_entry(id) != nullptr) {
            return fail(line_number, "out-of-range id did not return null");
        }
        ++checks;
    }
    if (observed_rows != 10) {
        return fail(line_number, "expected ten observed text rows");
    }
    ++checks;
    std::size_t empty_pairs = 0;
    for (std::size_t index = 0; index < report::examination_catalog_entry_count; ++index) {
        const auto* entry = report::examination_catalog_entry(static_cast<int>(index));
        if (entry != nullptr && !entry->has_observed_text && entry->description.empty() && entry->suggestion.empty()) {
            ++empty_pairs;
        }
    }
    if (empty_pairs != 1) {
        return fail(line_number, "expected one explicitly unobserved empty text pair");
    }
    ++checks;
    std::cout << "PASS report_catalog_vectors=" << rows << " checks=" << checks
              << " catalog_rows=" << rows << " observed_text_rows=" << observed_rows << '\n';
    if (argc >= 3) {
        std::size_t variation_rows = 0;
        std::size_t observed_variations = 0;
        std::size_t variation_checks = 0;
        if (validate_variation_table(argv[2], variation_rows, observed_variations, variation_checks) != 0) {
            return 1;
        }
        std::cout << "PASS report_variation_vectors=" << variation_rows
                  << " checks=" << variation_checks
                  << " variation_rows=" << variation_rows
                  << " observed_variation_rows=" << observed_variations << '\n';
    }
    if (argc >= 4) {
        std::size_t title_rows = 0;
        std::size_t title_checks = 0;
        if (validate_psych_title_table(argv[3], title_rows, title_checks) != 0) {
            return 1;
        }
        if (argc >= 5) {
            std::size_t judge_rows = 0;
            std::size_t observed_judges = 0;
            std::size_t judge_checks = 0;
            if (validate_psych_judge_table(argv[4], judge_rows, observed_judges, judge_checks) != 0) {
                return 1;
            }
        }
    }
    if (argc >= 6) {
        constexpr std::array<derived::FatigueState, 5> order = {
            derived::FatigueState::Attention, derived::FatigueState::Fatigue,
            derived::FatigueState::Healthy, derived::FatigueState::Excellent,
            derived::FatigueState::Unknown,
        };
        constexpr std::array<std::string_view, 5> tokens = {
            "attention", "fatigue", "healthy", "excellent", "unknown",
        };
        std::size_t status_rows = 0;
        std::size_t observed = 0;
        std::size_t status_checks = 0;
        if (validate_status_table<derived::FatigueState, report::BrainFatigueStateTextEntry>(
                                  argv[5], "brain_fatigue", order, tokens,
                                  report::brain_fatigue_state_text_entry, 4,
                                  status_rows, observed, status_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 7) {
        constexpr std::array<derived::VitalityState, 4> order = {
            derived::VitalityState::Unknown, derived::VitalityState::Low,
            derived::VitalityState::Normal, derived::VitalityState::High,
        };
        constexpr std::array<std::string_view, 4> tokens = {
            "unknown", "low", "normal", "high",
        };
        std::size_t status_rows = 0;
        std::size_t observed = 0;
        std::size_t status_checks = 0;
        if (validate_status_table<derived::VitalityState, report::VitalityStateTextEntry>(
                                  argv[6], "vitality", order, tokens,
                                  report::vitality_state_text_entry, 3,
                                  status_rows, observed, status_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 8) {
        constexpr std::array<derived::ConcentrationState, 4> order = {
            derived::ConcentrationState::Unknown, derived::ConcentrationState::Low,
            derived::ConcentrationState::Normal, derived::ConcentrationState::High,
        };
        constexpr std::array<std::string_view, 4> tokens = {
            "unknown", "low", "normal", "high",
        };
        std::size_t status_rows = 0;
        std::size_t observed = 0;
        std::size_t status_checks = 0;
        if (validate_status_table<derived::ConcentrationState, report::ConcentrationStateTextEntry>(
                                  argv[7], "concentration", order, tokens,
                                  report::concentration_state_text_entry, 3,
                                  status_rows, observed, status_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 9) {
        std::size_t metadata_rows = 0;
        std::size_t metadata_checks = 0;
        if (validate_state_metadata_table(argv[8], metadata_rows, metadata_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 10) {
        std::size_t explanation_rows = 0;
        std::size_t explanation_checks = 0;
        if (validate_explanation_table(argv[9], explanation_rows, explanation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 11) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_brain_fatigue_curve_annotation_table(
                argv[10], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 12) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_ie_change_curve_annotation_table(
                argv[11], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 13) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_ie_correlation_annotation_table(
                argv[12], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 14) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_def_curve_annotation_table(
                argv[13], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 15) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_brain_fatigue_field_annotation_table(
                argv[14], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 16) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_mind_distribution_heading_annotation_table(
                argv[15], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 17) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_state_of_mind_heading_annotation_table(
                argv[16], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 18) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_vitality_concentration_heading_annotation_table(
                argv[17], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    if (argc >= 19) {
        std::size_t annotation_rows = 0;
        std::size_t annotation_checks = 0;
        if (validate_ie_change_comment_annotation_table(
                argv[18], annotation_rows, annotation_checks) != 0) {
            return 1;
        }
    }
    return 0;
}
