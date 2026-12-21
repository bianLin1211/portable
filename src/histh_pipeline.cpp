#include "vibra/histh_pipeline.hpp"

#include "vibra/histh_statistics.hpp"
#include "vibra/histh_xml.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>

namespace vibra::portable {
namespace {

void append_number(std::string& out, double value) {
    char buffer[128];
    const auto converted = std::to_chars(buffer, buffer + sizeof buffer, value,
                                         std::chars_format::general,
                                         std::numeric_limits<double>::max_digits10);
    if (converted.ec == std::errc{}) out.append(buffer, converted.ptr);
}

void append_u64(std::string& out, std::uint64_t value) {
    char buffer[32];
    const auto converted = std::to_chars(buffer, buffer + sizeof buffer, value);
    if (converted.ec == std::errc{}) out.append(buffer, converted.ptr);
}

bool append_series(std::string& out, const char* name, const char* role,
                   const HisthSeriesSnapshot& series, const std::array<float, 256>& counts,
                   const std::int32_t peak_bin, const std::uint64_t raw_samples,
                   float c_fps) {
    HisthSummary summary{};
    if (!histh_weighted_summary(counts.data(), counts.size(), c_fps, summary)) return false;
    if (summary.peak_bin != peak_bin) return false;
    std::uint32_t nonzero_bins = 0;
    for (float value : counts) nonzero_bins += value > 0.0f ? 1u : 0u;
    out += "        \"";
    out += name;
    out += "\": {\n          \"role\": \"";
    out += role;
    out += "\",\n          \"raw_sample_count\": ";
    append_u64(out, raw_samples);
    out += ",\n          \"nonzero_bins\": ";
    append_u64(out, nonzero_bins);
    out += ",\n          \"cFPS\": ";
    append_number(out, static_cast<double>(c_fps));
    out += ",\n          \"vMax\": "; append_number(out, summary.maximum_count);
    out += ",\n          \"vMin\": "; append_number(out, summary.minimum_count);
    out += ",\n          \"xMax\": "; append_u64(out, static_cast<std::uint64_t>(summary.peak_bin));
    out += ",\n          \"xMaxA\": "; append_u64(out, static_cast<std::uint64_t>(peak_bin));
    out += ",\n          \"M\": "; append_number(out, summary.mean_frequency);
    out += ",\n          \"S\": "; append_number(out, summary.sigma);
    out += ",\n          \"D\": "; append_number(out, summary.variance);
    out += "\n        }";
    return true;
}

bool append_category(std::string& out, const HisthCategorySnapshot& category,
                     float c_fps) {
    if (!append_series(out, "n_b0", "recovered_n_raw_luminance_row_histogram",
                       category.n_b0, category.n_b0.n_counts,
                       category.n_b0.n_peak_bin, category.n_b0.n_samples, c_fps)) return false;
    out += ",\n";
    return append_series(out, "f_b0", "recovered_f_aux_row_segment_histogram",
                         category.f_b0, category.f_b0.f_counts,
                         category.f_b0.f_peak_bin, category.f_b0.f_samples, c_fps);
}

bool write_temp(const std::string& path, const std::string& bytes) {
    const std::string temporary = path + ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) return false;
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        if (!stream) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
    }
    return true;
}

}  // namespace

bool format_histh_wallclock(std::chrono::system_clock::time_point instant,
                            HisthWallClock& output) noexcept {
    try {
        const std::time_t raw = std::chrono::system_clock::to_time_t(instant);
        std::tm tm{};
#ifdef _WIN32
        if (gmtime_s(&tm, &raw) != 0) return false;
#else
        if (gmtime_r(&raw, &tm) == nullptr) return false;
#endif
        char compact[32];
        char iso[32];
        const std::size_t a = std::strftime(compact, sizeof compact, "%Y%m%d%H%M%S", &tm);
        const std::size_t b = std::strftime(iso, sizeof iso, "%Y-%m-%dT%H:%M:%SZ", &tm);
        if (a != 14u || b != 20u) return false;
        output.compact_utc.assign(compact, a);
        output.iso_utc.assign(iso, b);
        return true;
    } catch (...) {
        return false;
    }
}

bool render_histh_artifacts(const HisthMeasurementSnapshot& snapshot,
                            std::string_view version,
                            const HisthWallClock& started,
                            const HisthWallClock& finished,
                            std::string& xml_output,
                            std::string& metadata_json_output) {
    if (snapshot.accepted_frames < 2u || snapshot.evaluated_lanes_per_frame == 0u ||
        !(snapshot.measurement_fps > 0.0f) || !std::isfinite(snapshot.measurement_fps) ||
        !std::isfinite(snapshot.configured_max_fps) || snapshot.configured_max_fps < 0.0 ||
        !std::isfinite(snapshot.sampling_interval_seconds) || snapshot.sampling_interval_seconds < 0.0 ||
        snapshot.source_frames_seen < snapshot.accepted_frames ||
        snapshot.skipped_by_rate_limit != snapshot.source_frames_seen - snapshot.accepted_frames ||
        snapshot.aligned.n_b0.n_peak_bin < 0 || snapshot.aligned.f_b0.f_peak_bin < 0 ||
        snapshot.unaligned.n_b0.n_peak_bin < 0 || snapshot.unaligned.f_b0.f_peak_bin < 0) {
        return false;
    }
    if (snapshot.configured_max_fps > 0.0) {
        const double interval = 1.0 / snapshot.configured_max_fps;
        if (!(snapshot.sampling_interval_seconds > 0.0) ||
            std::fabs(snapshot.sampling_interval_seconds - interval) > interval * 1e-12) return false;
        if (static_cast<double>(snapshot.measurement_fps) >
            snapshot.configured_max_fps * (1.0 + 1e-5) + 1e-5) return false;
    } else if (snapshot.sampling_interval_seconds != 0.0 ||
               snapshot.skipped_by_rate_limit != 0u) {
        return false;
    }
    HisthXmlCategoriesDocumentInput input{};
    input.version = version;
    input.start_date = started.compact_utc;
    input.end_date = finished.compact_utc;
    input.measurement_fps = snapshot.measurement_fps;
    input.aligned.n_b0 = {snapshot.aligned.n_b0.n_counts.data(), snapshot.c_fps,
                          snapshot.aligned.n_b0.n_peak_bin};
    input.aligned.f_b0 = {snapshot.aligned.f_b0.f_counts.data(), snapshot.c_fps,
                          snapshot.aligned.f_b0.f_peak_bin};
    input.unaligned.n_b0 = {snapshot.unaligned.n_b0.n_counts.data(), snapshot.c_fps,
                            snapshot.unaligned.n_b0.n_peak_bin};
    input.unaligned.f_b0 = {snapshot.unaligned.f_b0.f_counts.data(), snapshot.c_fps,
                            snapshot.unaligned.f_b0.f_peak_bin};
    std::string xml;
    if (!format_histh_xml_categories_document(input, xml)) return false;

    const std::uint64_t total_observed =
        snapshot.accepted_frames * snapshot.evaluated_lanes_per_frame;
    const std::uint64_t n_total = snapshot.aligned.n_b0.n_samples +
                                  snapshot.unaligned.n_b0.n_samples;
    if (n_total != total_observed) return false;

    std::string out;
    out.reserve(12000);
    out += "{\n  \"schema\": \"vibra-portable-histh-measurement/v1\",\n";
    out += "  \"artifact\": \"_histH.xml\",\n";
    out += "  \"native_report_equivalent\": false,\n";
    out += "  \"claim\": \"independently measured with recovered native report-row histogram leaves over actual portable luminance; not a reconstruction of the vendor report accumulator\",\n";
    out += "  \"producer\": \"vibra_portable DefaultStreamAnalyzer.recovered_report_histh_measurement\",\n";
    out += "  \"wallclock\": {\"start_utc\": \""; out += started.iso_utc;
    out += "\", \"end_utc\": \""; out += finished.iso_utc;
    out += "\", \"start_date\": \""; out += started.compact_utc;
    out += "\", \"end_date\": \""; out += finished.compact_utc; out += "\"},\n";
    out += "  \"geometry\": {\"width\": "; append_u64(out, snapshot.width);
    out += ", \"height\": "; append_u64(out, snapshot.height);
    out += ", \"evaluated_rows\": \"2..height-3 inclusive\"},\n";
    out += "  \"source\": {\"first_time_seconds\": "; append_number(out, snapshot.first_source_time);
    out += ", \"last_time_seconds\": "; append_number(out, snapshot.last_source_time);
    out += ", \"duration_seconds\": "; append_number(out, snapshot.duration_seconds);
    out += ", \"time_unit\": \"seconds\"},\n";
    out += "  \"measurement\": {\"accepted_frames\": "; append_u64(out, snapshot.accepted_frames);
    out += ", \"evaluated_lanes_per_frame\": "; append_u64(out, snapshot.evaluated_lanes_per_frame);
    out += ", \"total_evaluated_lanes\": "; append_u64(out, total_observed);
    out += ", \"window\": \"selected_histogram_frames_single_pass\", \"sliding_window\": false";
    out += ", \"selected_frame_ordinal_first\": 0, \"selected_frame_ordinal_last\": ";
    append_u64(out, snapshot.accepted_frames - 1u);
    out += ", \"measurement_fps\": "; append_number(out, static_cast<double>(snapshot.measurement_fps));
    out += ", \"c_fps\": "; append_number(out, static_cast<double>(snapshot.c_fps));
    out += ", \"fps_definition\": \"(accepted_frames-1)/(last_source_time-first_source_time)\"},\n";
    out += "  \"sampling\": {\"policy\": \"";
    out += snapshot.configured_max_fps > 0.0 ? "source_time_min_interval" : "every_frame";
    out += "\", \"configured_max_fps\": "; append_number(out, snapshot.configured_max_fps);
    out += ", \"minimum_interval_seconds\": "; append_number(out, snapshot.sampling_interval_seconds);
    out += ", \"source_frames_seen\": "; append_u64(out, snapshot.source_frames_seen);
    out += ", \"histogram_frames_selected\": "; append_u64(out, snapshot.accepted_frames);
    out += ", \"skipped_by_rate_limit\": "; append_u64(out, snapshot.skipped_by_rate_limit);
    out += ", \"selection_clock\": \"source timestamp supplied to DefaultStreamAnalyzer.push\", \"rule\": \"select the first source frame, then a frame when source_time - last_selected_source_time + tolerance >= 1/configured_max_fps; tolerance=max(1e-12, interval*1e-9)\", \"source_frame_ordinals_retained\": false, \"non_histh_metrics_remain_per_source_frame\": true},\n";
    out += "  \"estimator\": {\n";
    out += "    \"n_b0\": {\"stage\": \"luminance rows y=2..height-3; recovered N entry via native report row producer\", \"quantity\": \"n_raw, input mono_f32_from_bgr24 row samples\", \"rounding\": \"nearest-even to int32, signed low word, clamp at 255; native producer clears bin 0 after counting\", \"source_rvas\": [\"0x387430\", \"0x387500\", \"0x392690\"]},\n";
    out += "    \"f_b0\": {\"stage\": \"the same luminance rows with controlled bounds left=0, right=width, split=width/2; recovered F entry via native report row producer\", \"quantity\": \"f_aux over half-open [0,width/2) and [width/2,width) sample ranges\", \"rounding\": \"binary32 sample+0.5 truncated toward zero, integer zero omitted, clamp at 255; native producer clears bin 0 after counting\", \"source_rvas\": [\"0x387030\", \"0x392690\"]},\n";
    out += "    \"aligned\": \"independent portable stratum: even absolute interior row y (y%2==0)\",\n";
    out += "    \"unaligned\": \"independent portable stratum: odd absolute interior row y (y%2==1)\",\n";
    out += "    \"series_are_distinct\": true,\n";
    out += "    \"n_accumulation\": \"N uses producer n_raw; F uses the distinct producer f_aux; no fallback or cross-copy\",\n";
    out += "    \"frame_aggregation\": \"selected frames are added per bin in uint64, then narrowed once to binary32 for the snapshot\",\n";
    out += "    \"bounds_are\": {\"left\": 0, \"right\": \"width\", \"split\": \"width/2\", \"controlled_producer_parameter_not_vendor_contour\"},\n";
    out += "    \"xml_block_summary_stratum\": \"aligned\"\n  },\n";
    out += "  \"series_float32\": {\n    \"aligned\": {\n";
    if (!append_category(out, snapshot.aligned, snapshot.c_fps)) return false;
    out += "\n    },\n    \"unaligned\": {\n";
    if (!append_category(out, snapshot.unaligned, snapshot.c_fps)) return false;
    out += "\n    }\n  },\n";
    out += "  \"xml_contract\": {\"version\": \"";
    // version is already validated printable ASCII by the XML writer.
    out += std::string(version);
    out += "\", \"sections\": [\"ALIGNED\", \"UNALIGNED\"], \"series_order\": [\"N_B0 id=1 h=0\", \"F_B0 id=2 h=1\"], \"bins_per_section\": 512, \"fractional_digits\": 6},\n";
    out += "  \"unresolved\": [\n";
    out += "    \"The recovered row producer is a verified working histogram upstream. Vendor report window aggregation, node/channel selection, temporal gating, float32 summation order and final persistence are not recovered; these counts are not asserted to equal the final vendor report N/F.\",\n";
    out += "    \"The portable max_fps ceiling is a disclosed source-time minimum-interval sampler. Vendor FPSMAXR/FPSOUT gating and its precise frame selection are not recovered; matching a configured value of 5 does not establish native report equivalence.\",\n";
    out += "    \"Vendor ALIGNED/UNALIGNED semantics are unknown; the two portable strata above are independent row-parity measurements.\",\n";
    out += "    \"The XML has only one N and one F BLOCK header; those headers summarize ALIGNED. Both strata are fully summarized above.\"\n";
    out += "  ]\n}\n";

    xml_output.swap(xml);
    metadata_json_output.swap(out);
    return true;
}

bool write_histh_artifacts(const HisthMeasurementSnapshot& snapshot,
                           std::string_view version,
                           const HisthWallClock& started,
                           const HisthWallClock& finished,
                           const std::string& xml_path,
                           const std::string& metadata_json_path,
                           std::string& error) {
    std::string xml, json;
    if (xml_path.empty() || metadata_json_path.empty() ||
        xml_path == metadata_json_path) {
        error = "histH publication requires two distinct output paths";
        return false;
    }
    if (!render_histh_artifacts(snapshot, version, started, finished, xml, json)) {
        error = "histH measurement is unavailable or invalid (need >=2 accepted frames, both row strata, nonzero N and F mass)";
        return false;
    }
    const std::string xml_temp = xml_path + ".tmp";
    const std::string json_temp = metadata_json_path + ".tmp";
    if (!write_temp(xml_path, xml) || !write_temp(metadata_json_path, json)) {
        std::error_code ignored;
        std::filesystem::remove(xml_temp, ignored);
        std::filesystem::remove(json_temp, ignored);
        error = "cannot write histH temporary artifacts";
        return false;
    }
    std::error_code ec;
    // The production wrapper supplies an already-created temporary target;
    // Windows rename does not replace an existing file.
    std::filesystem::remove(xml_path, ec);
    ec.clear();
    std::filesystem::rename(xml_temp, xml_path, ec);
    if (ec) {
        std::filesystem::remove(xml_temp, ec);
        std::filesystem::remove(json_temp, ec);
        error = "cannot publish histH XML";
        return false;
    }
    std::filesystem::remove(metadata_json_path, ec);
    ec.clear();
    std::filesystem::rename(json_temp, metadata_json_path, ec);
    if (ec) {
        std::filesystem::remove(xml_path, ec);
        std::filesystem::remove(json_temp, ec);
        error = "cannot publish histH provenance JSON; XML withdrawn";
        return false;
    }
    return true;
}

}  // namespace vibra::portable
