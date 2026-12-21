#include "vibra/histh_xml.hpp"

#include "vibra/histh_statistics.hpp"

#include <charconv>
#include <cmath>
#include <system_error>

namespace vibra::portable {
namespace {

bool printable_ascii(std::string_view text) {
    if (text.empty()) return false;
    for (const unsigned char ch : text) {
        if (ch < 0x20 || ch > 0x7e) return false;
    }
    return true;
}

bool append_escaped(std::string& output, std::string_view text) {
    for (const char ch : text) {
        switch (ch) {
            case '&': output += "&amp;"; break;
            case '<': output += "&lt;"; break;
            case '>': output += "&gt;"; break;
            default: output.push_back(ch); break;
        }
    }
    return true;
}

bool append_fixed6(std::string& output, float value) {
    if (!std::isfinite(value)) return false;
    char buffer[128];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value,
                                      std::chars_format::fixed, 6);
    if (result.ec != std::errc{} || result.ptr == buffer) return false;
    output.append(buffer, result.ptr);
    return true;
}

bool append_integer(std::string& output, std::int32_t value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    if (result.ec != std::errc{} || result.ptr == buffer) return false;
    output.append(buffer, result.ptr);
    return true;
}

struct PreparedBlock {
    HisthSummary summary;
    float c_fps = 0.0f;
    std::int32_t x_max_a = 0;
};

bool prepare_block(const HisthXmlBlockInput& input, PreparedBlock& result) {
    if (input.counts == nullptr || !std::isfinite(input.c_fps) || input.c_fps <= 0.0f) {
        return false;
    }
    HisthSummary summary;
    if (!histh_weighted_summary(input.counts, HisthXmlBlockInput::bin_count,
                                input.c_fps, summary)) {
        return false;
    }
    if (summary.peak_bin < 0 || summary.peak_bin >= static_cast<std::int32_t>(HisthXmlBlockInput::bin_count)) {
        return false;
    }
    result.summary = summary;
    result.c_fps = input.c_fps;
    result.x_max_a = input.x_max_a;
    return true;
}

bool append_block_header(std::string& output, std::int32_t id,
                         const char* name, const PreparedBlock& block) {
    output += "<BLOCK id=\"";
    if (!append_integer(output, id)) return false;
    output += "\" name=\"";
    output += name;
    output += "\">\r\n\t<cFPS>";
    if (!append_fixed6(output, block.c_fps)) return false;
    output += "</cFPS>\r\n\t<vMax>";
    if (!append_fixed6(output, block.summary.maximum_count)) return false;
    output += "</vMax>\r\n\t<vMin>";
    if (!append_fixed6(output, block.summary.minimum_count)) return false;
    output += "</vMin>\r\n\t<xMax>";
    if (!append_integer(output, block.summary.peak_bin)) return false;
    output += "</xMax>\r\n\t<xMaxA>";
    if (!append_integer(output, block.x_max_a)) return false;
    output += "</xMaxA>\r\n\t<M>";
    if (!append_fixed6(output, block.summary.mean_frequency)) return false;
    output += "</M>\r\n\t<S>";
    if (!append_fixed6(output, block.summary.sigma)) return false;
    output += "</S>\r\n\t<D>";
    if (!append_fixed6(output, block.summary.variance)) return false;
    output += "</D>\r\n</BLOCK>\r\n";
    return true;
}

bool append_samples(std::string& output, const char* section,
                    const float* n_counts, const float* f_counts) {
    output += "<";
    output += section;
    output += ">\r\n";
    for (std::size_t bin = 0; bin < HisthXmlBlockInput::bin_count; ++bin) {
        for (std::size_t series = 0; series < 2; ++series) {
            output += "\t<V h=\"";
            if (!append_integer(output, static_cast<std::int32_t>(series))) return false;
            output += "\" n=\"";
            if (!append_integer(output, static_cast<std::int32_t>(bin))) return false;
            output += "\">";
            if (!append_fixed6(output, series == 0 ? n_counts[bin] : f_counts[bin])) {
                return false;
            }
            output += "</V>\r\n";
        }
    }
    output += "</";
    output += section;
    output += ">\r\n";
    return true;
}

}  // namespace

bool format_histh_xml_document(const HisthXmlDocumentInput& input,
                               std::string& output) {
    HisthXmlCategoriesDocumentInput categories{};
    categories.version = input.version;
    categories.start_date = input.start_date;
    categories.end_date = input.end_date;
    categories.measurement_fps = input.measurement_fps;
    categories.aligned.n_b0 = input.n_b0;
    categories.aligned.f_b0 = input.f_b0;
    categories.unaligned = categories.aligned;
    return format_histh_xml_categories_document(categories, output);
}

bool format_histh_xml_categories_document(
    const HisthXmlCategoriesDocumentInput& input, std::string& output) {
    if (!printable_ascii(input.version) || !printable_ascii(input.start_date) ||
        !printable_ascii(input.end_date) || !std::isfinite(input.measurement_fps) ||
        input.measurement_fps <= 0.0f) {
        return false;
    }
    PreparedBlock n_block, f_block;
    PreparedBlock unaligned_n, unaligned_f;
    if (!prepare_block(input.aligned.n_b0, n_block) ||
        !prepare_block(input.aligned.f_b0, f_block) ||
        !prepare_block(input.unaligned.n_b0, unaligned_n) ||
        !prepare_block(input.unaligned.f_b0, unaligned_f)) {
        return false;
    }

    std::string candidate;
    candidate.reserve(36000);
    candidate += "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<hist>\r\n<VER>";
    append_escaped(candidate, input.version);
    candidate += "</VER>\r\n<mFPS>";
    if (!append_fixed6(candidate, input.measurement_fps)) return false;
    candidate += "</mFPS>\r\n<sDATE>";
    append_escaped(candidate, input.start_date);
    candidate += "</sDATE>\r\n<eDATE>";
    append_escaped(candidate, input.end_date);
    candidate += "</eDATE>\r\n";
    if (!append_block_header(candidate, 1, "VI_VAR_HIST_N_B0", n_block)) return false;
    if (!append_block_header(candidate, 2, "VI_VAR_HIST_F_B0", f_block)) return false;
    if (!append_samples(candidate, "ALIGNED", input.aligned.n_b0.counts,
                        input.aligned.f_b0.counts)) return false;
    if (!append_samples(candidate, "UNALIGNED", input.unaligned.n_b0.counts,
                        input.unaligned.f_b0.counts)) return false;
    candidate += "</hist>\r\n";

    // Nothing above mutates output, so a rejected or failed write is atomic.
    output.swap(candidate);
    return true;
}

}  // namespace vibra::portable
