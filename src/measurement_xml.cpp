#include "vibra/measurement_xml.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <system_error>

namespace vibra::portable {
namespace {

bool printable_ascii(std::string_view text, bool allow_empty) {
    if (text.empty() && !allow_empty) return false;
    for (const unsigned char ch : text) {
        if (ch < 0x20 || ch > 0x7e) return false;
    }
    return true;
}

bool has_nonspace(std::string_view text) {
    for (const char ch : text) {
        if (ch != ' ' && ch != '\t') return true;
    }
    return false;
}

void append_escaped(std::string& output, std::string_view text) {
    for (const char ch : text) {
        switch (ch) {
            case '&': output += "&amp;"; break;
            case '<': output += "&lt;"; break;
            case '>': output += "&gt;"; break;
            default: output.push_back(ch); break;
        }
    }
}

bool append_fixed16(std::string& output, float value) {
    // Reject NaN and infinities without losing the sign bit of negative zero.
    if (!std::isfinite(value)) return false;
    char buffer[128];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value,
                                      std::chars_format::fixed, 16);
    if (result.ec != std::errc{} || result.ptr == buffer) return false;
    output.append(buffer, result.ptr);
    return true;
}

bool append_field(std::string& output, const char* name, float value) {
    output += "\t\t\t<";
    output += name;
    output += ">";
    if (!append_fixed16(output, value)) return false;
    output += "</";
    output += name;
    output += ">\n";
    return true;
}

bool append_group(std::string& output, const char* name,
                  const MeasurementFactorInput* items, std::size_t count,
                  bool include_id) {
    output += "\t<";
    output += name;
    output += ">\n";
    for (std::size_t i = 0; i < count; ++i) {
        const MeasurementFactorInput& item = items[i];
        output += "\t\t<item>\n\t\t\t<title>";
        append_escaped(output, item.title);
        output += "</title>\n";
        if (!append_field(output, "M", item.mean) ||
            !append_field(output, "S", item.sigma) ||
            !append_field(output, "Vi", item.vi) ||
            !append_field(output, "BMin", item.b_min) ||
            !append_field(output, "CMin", item.c_min) ||
            !append_field(output, "BMax", item.b_max) ||
            !append_field(output, "CMax", item.c_max)) {
            return false;
        }
        if (include_id) {
            output += "\t\t\t<id>";
            append_escaped(output, item.id);
            output += "</id>\n";
        }
        output += "\t\t</item>\n";
    }
    output += "\t</";
    output += name;
    output += ">\n";
    return true;
}

bool validate_group(const MeasurementFactorInput* items, std::size_t count,
                    bool include_id) {
    if (items == nullptr || count == 0) return false;
    for (std::size_t i = 0; i < count; ++i) {
        const MeasurementFactorInput& item = items[i];
        if (!printable_ascii(item.title, true)) return false;
        if (include_id) {
            if (!printable_ascii(item.id, false) || !has_nonspace(item.id)) return false;
        } else if (!item.id.empty()) {
            return false;
        }
        if (!std::isfinite(item.mean) || !std::isfinite(item.sigma) ||
            !std::isfinite(item.vi) || !std::isfinite(item.b_min) ||
            !std::isfinite(item.c_min) || !std::isfinite(item.b_max) ||
            !std::isfinite(item.c_max)) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool format_primary_measurement_xml(const PrimaryMeasurementXmlInput& input,
                                    std::string& output) {
    if (input.m_items == nullptr || input.m1_items == nullptr || input.m2_items == nullptr) {
        return false;
    }
    if (input.item_count != 49 && input.item_count != 50) return false;
    const bool include_id = input.item_count == 50;
    if (!validate_group(input.m_items, input.item_count, include_id) ||
        !validate_group(input.m1_items, input.item_count, include_id) ||
        !validate_group(input.m2_items, input.item_count, include_id)) {
        return false;
    }

    std::string candidate;
    candidate.reserve(36000);
    candidate += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<stat>\n";
    if (!append_group(candidate, "M", input.m_items, input.item_count, include_id) ||
        !append_group(candidate, "M1", input.m1_items, input.item_count, include_id) ||
        !append_group(candidate, "M2", input.m2_items, input.item_count, include_id)) {
        return false;
    }
    candidate += "</stat>\n";
    output.swap(candidate);
    return true;
}

}  // namespace vibra::portable
