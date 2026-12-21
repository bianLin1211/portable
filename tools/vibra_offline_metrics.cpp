// Offline integration driver for the verified portable scalar kernels.
// This is not a native numerical oracle and does not implement Aura rows,
// video decoding, capture, scheduling, or a user interface.
#include "vibra/default_stream.hpp"
#include "vibra/f6_report_factor_accumulator.hpp"
#include "vibra/f6f9_report_groups_candidate.hpp"
#include "vibra/histh_pipeline.hpp"
#include "f1x_map_dump.hpp"
#include "spectrum_dump.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <errno.h>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

void usage(std::ostream& out) {
    out << "Usage: vibra_offline_metrics --width W --height H --fps RATE"
           " [--engine-offset SECONDS] [--spectrum-output FILE] [--map-output FILE]"
           " [--histh-xml FILE --histh-metadata-json FILE]"
           " [--histh-max-fps RATE (0=unlimited, default 5)]\n"
        << "Read tightly packed BGR24 frames from standard input, one after\n"
        << "another with no per-frame header, and write one TSV row per frame\n"
        << "to standard output. Timestamps are uniform synthetic engine time:\n"
        << "time_s = engine_offset + (zero_based_frame_index + 1) / fps.\n"
        << "The optional engine_offset models startup clock; default zero.\n"
        << "The video decoder must\n"
        << "emit the declared dimensions and constant frame rate; this program\n"
        << "does not parse media timestamps or encode video.\n"
        << "The numeric scope is the portable default F1X -> ratio/history ->\n"
        << "128-point frequency and ProcDT -> F6..F9 path. It is not a complete\n"
        << "VibraImage detector and does not emit Aura rows or images.\n";
    out << "Optional --spectrum-output writes the already-computed 64-bin\n"
           "normalized FFT magnitude and its 256-entry frequency histogram as\n"
           "a versioned little-endian binary diagnostic side channel.\n";
    out << "Optional --map-output retains only the latest accepted default F1X\n"
           "respond/alive uint32 output maps using a caller-supplied identity\n"
           "LUT 0..255, written as a bounded little-endian diagnostic sidecar\n"
           "at successful exit. It is not an Aura or vendor-coloured image.\n";
    out << "The analyzer always uses the observed default monochrome input and\n"
           "F1X kernel; experimental scalar or colour-input modes are removed.\n";
    out << "Optional --report-candidate-json writes a non-native F6 normalization\n"
           "candidate over this stream's published F6 rows; it is not vendor XML.\n";
    out << "Optional --report-groups-candidate-json writes the additive non-native\n"
           "R83 group arithmetic over paired published F6/F9 rows; it is not vendor XML.\n";
    out << "Optional --histh-max-fps caps only the histH source-time sample rate;\n"
           "default 5, zero observes every frame. Other TSV metrics stay per-frame.\n";
}

bool parse_u32(const std::string& text, std::uint32_t& value) {
    if (text.empty() || text[0] < '0' || text[0] > '9') return false;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(text.c_str(), &end, 10);
    if (errno != 0 || end != text.c_str() + text.size() ||
        parsed > std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

bool parse_fps(const std::string& text, double& value) {
    if (text.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (errno != 0 || end != text.c_str() + text.size() ||
        !std::isfinite(parsed) || parsed <= 0.0) {
        return false;
    }
    value = parsed;
    return true;
}

void put_float(std::ostream& out, float value) {
    out << std::setprecision(std::numeric_limits<float>::max_digits10) << value;
}

int run(std::uint32_t width, std::uint32_t height, double fps,
        double engine_offset, const std::string& spectrum_output,
        const std::string& map_output, const std::string& report_candidate_json,
        const std::string& report_groups_candidate_json,
        const std::string& histh_xml, const std::string& histh_metadata_json,
        double histh_max_fps) {
    using vibra::portable::Bgr24Frame;
    using vibra::portable::DefaultStreamAnalyzer;
    using vibra::portable::FrameSpectrum128;

    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (h != 0u && w > std::numeric_limits<std::size_t>::max() / h) {
        std::cerr << "image dimensions overflow size_t\n";
        return 2;
    }
    const std::size_t pixels = w * h;
    if (pixels > std::numeric_limits<std::size_t>::max() / 3u) {
        std::cerr << "frame byte count overflows size_t\n";
        return 2;
    }
    const std::size_t frame_bytes = pixels * 3u;
    if (frame_bytes >
        static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) {
        std::cerr << "frame byte count exceeds streamsize\n";
        return 2;
    }
    DefaultStreamAnalyzer analyzer(width, height);
    analyzer.set_histh_max_fps(histh_max_fps);
    const auto histh_started = std::chrono::system_clock::now();
    vibra::portable::F6ReportFactorAccumulator report_candidate;
    vibra::portable::F6F9ReportGroupsAccumulator report_groups_candidate;
    std::unique_ptr<vibra::portable::tooling::F1xMapDumpWriter> map_dump;
    std::array<std::uint32_t, 256> map_lut{};
    std::vector<std::uint32_t> map_respond;
    std::vector<std::uint32_t> map_alive;
    vibra::portable::F1xMappedOutputs map_request{};
    if (!map_output.empty()) {
        map_dump = std::make_unique<vibra::portable::tooling::F1xMapDumpWriter>(
            map_output, width, height);
        for (std::size_t i = 0; i < map_lut.size(); ++i) {
            map_lut[i] = static_cast<std::uint32_t>(i);
        }
        map_respond.assign(pixels, 0u);
        map_alive.assign(pixels, 0u);
        map_request.lut = map_lut.data();
        map_request.respond_output = map_respond.data();
        map_request.alive_output = map_alive.data();
    }
    std::unique_ptr<vibra::portable::tooling::SpectrumDumpWriter> spectrum_dump;
    if (!spectrum_output.empty()) {
        spectrum_dump =
            std::make_unique<vibra::portable::tooling::SpectrumDumpWriter>(spectrum_output);
    }
    std::vector<std::uint8_t> bytes(frame_bytes);
    const float nan = std::numeric_limits<float>::quiet_NaN();

    std::cout << "frame\ttime_s\tsum_current\tsum_respond\tsum_alive"
                 "\tsum_central\tsum_peripheral\tcentral_vectors"
                 "\tperipheral_vectors\trespond_lanes\tevaluated_lanes"
                 "\tf1x_ratio\tf1x_delta\tmean_current\tmean_respond"
                 "\tf1x_history_releases\tspectrum_ready\tf5x"
                 "\thigh_to_low_ratio\tperiod_published\tf6\tf7\tf8\tf9\n";
    if (!std::cout) {
        std::cerr << "cannot write TSV header\n";
        return 3;
    }

    std::uint64_t processed = 0;
    double previous_time = 0.0;
    for (;;) {
        std::cin.read(reinterpret_cast<char*>(bytes.data()),
                      static_cast<std::streamsize>(frame_bytes));
        const std::streamsize got = std::cin.gcount();
        if (got == 0) {
            if (std::cin.eof()) break;
            std::cerr << "input error before frame " << processed << '\n';
            return 3;
        }
        if (got != static_cast<std::streamsize>(frame_bytes)) {
            std::cerr << "truncated input frame at index " << processed
                      << ": got " << got << " bytes, expected " << frame_bytes
                      << '\n';
            return 3;
        }
        const double timestamp =
            engine_offset + static_cast<double>(processed + 1u) / fps;
        if (!std::isfinite(timestamp) ||
            (processed != 0u && !(timestamp > previous_time))) {
            std::cerr << "synthetic timestamp is not strictly increasing at frame "
                      << processed << '\n';
            return 3;
        }
        const auto frame = Bgr24Frame::copy(
            bytes.data(), bytes.size(), width, height);
        if (!frame) {
            std::cerr << "cannot construct BGR24 frame " << processed << '\n';
            return 3;
        }
        const auto result = analyzer.push_with_mapped(
            *frame, timestamp, map_dump ? &map_request : nullptr);
        if (!result) {
            std::cerr << "default stream rejected frame " << processed << '\n';
            return 3;
        }
        if (map_dump) map_dump->append(processed, map_respond, map_alive);
        FrameSpectrum128 spectrum{};
        const bool ready = analyzer.analyze_spectrum(spectrum);
        if (ready && spectrum_dump) spectrum_dump->append(processed, spectrum);
        const float f5x = ready ? spectrum.tension.f5x : nan;
        const float ratio = ready ? spectrum.tension.high_to_low_ratio : nan;
        const bool period = result->period_publication.has_value();
        if (period) report_candidate.add_published(result->period_publication->f6);
        if (period) {
            report_groups_candidate.add_published(result->period_publication->f6,
                                                  result->period_publication->f9);
        }

        // The declared BGR byte vector is kept separate from the portable
        // snapshot; no output here is claimed as a native golden until compared
        // separately with native values.
        std::cout << processed << '\t'
                  << std::setprecision(std::numeric_limits<double>::max_digits10)
                  << timestamp << '\t';
        put_float(std::cout, result->f1x.sum_current);
        std::cout << '\t';
        put_float(std::cout, result->f1x.sum_respond);
        std::cout << '\t';
        put_float(std::cout, result->f1x.sum_alive);
        std::cout << '\t';
        put_float(std::cout, result->f1x.sum_central);
        std::cout << '\t';
        put_float(std::cout, result->f1x.sum_peripheral);
        std::cout << '\t' << result->f1x.central_vectors
                  << '\t' << result->f1x.peripheral_vectors
                  << '\t' << result->f1x.respond_lanes
                  << '\t' << result->f1x.evaluated_lanes << '\t';
        put_float(std::cout, result->f1x_ratio);
        std::cout << '\t';
        put_float(std::cout, result->f1x_delta);
        std::cout << '\t';
        put_float(std::cout, result->mean_current);
        std::cout << '\t';
        put_float(std::cout, result->mean_respond);
        std::cout << '\t' << result->f1x_history_releases << '\t'
                  << (ready ? 1 : 0) << '\t';
        put_float(std::cout, f5x);
        std::cout << '\t';
        put_float(std::cout, ratio);
        std::cout << '\t' << (period ? 1 : 0) << '\t';
        put_float(std::cout, period ? result->period_publication->f6 : nan);
        std::cout << '\t';
        put_float(std::cout, period ? result->period_publication->f7 : nan);
        std::cout << '\t';
        put_float(std::cout, period ? result->period_publication->f8 : nan);
        std::cout << '\t';
        put_float(std::cout, period ? result->period_publication->f9 : nan);
        std::cout << '\n';
        if (!std::cout) {
            std::cerr << "output error after frame " << processed << '\n';
            return 3;
        }
        previous_time = timestamp;
        ++processed;
    }
    std::cout.flush();
    if (!std::cout) {
        std::cerr << "cannot flush TSV output\n";
        return 3;
    }
    if (spectrum_dump) spectrum_dump->finish();
    if (map_dump) map_dump->finish();
    if (!histh_xml.empty()) {
        const auto histh_finished = std::chrono::system_clock::now();
        vibra::portable::HisthMeasurementSnapshot snapshot{};
        vibra::portable::HisthWallClock started_clock{}, finished_clock{};
        std::string error;
        if (!analyzer.histh_snapshot(snapshot) ||
            !vibra::portable::format_histh_wallclock(histh_started, started_clock) ||
            !vibra::portable::format_histh_wallclock(histh_finished, finished_clock) ||
            !vibra::portable::write_histh_artifacts(
                snapshot, "7.0", started_clock, finished_clock,
                histh_xml, histh_metadata_json, error)) {
            std::cerr << "histH publication failed: "
                      << (error.empty() ? "upstream measurement unavailable" : error)
                      << '\n';
            return 4;
        }
    }
    if (!report_candidate_json.empty()) {
        const auto candidate = report_candidate.finish();
        if (!vibra::portable::write_f6_report_factor_candidate_json(
                candidate, report_candidate_json)) {
            std::cerr << "cannot write F6 report candidate JSON\n";
            return 4;
        }
    }
    if (!report_groups_candidate_json.empty()) {
        const auto candidate = report_groups_candidate.finish();
        if (!vibra::portable::write_report_groups_candidate_json(
                candidate, report_groups_candidate_json)) {
            std::cerr << "cannot write report groups candidate JSON\n";
            return 4;
        }
    }
    std::cerr << "vibra_offline_metrics frames=" << processed
              << " width=" << width << " height=" << height
              << " fps=" << fps
              << " histh_max_fps=" << histh_max_fps
              << " time=uniform_synthetic engine_offset=" << engine_offset;
    std::cerr << " scope=f1x_frequency_period_only\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::uint32_t width = 0, height = 0;
    double fps = 0.0, engine_offset = 0.0;
    double histh_max_fps = 5.0;
    bool have_histh_max_fps = false;
    std::string spectrum_output, map_output, report_candidate_json,
        report_groups_candidate_json, histh_xml, histh_metadata_json;
    bool have_width = false, have_height = false, have_fps = false;
    bool have_offset = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            usage(std::cout);
            return 0;
        }
        if (arg != "--width" && arg != "--height" && arg != "--fps" &&
            arg != "--engine-offset" && arg != "--spectrum-output" &&
             arg != "--map-output" && arg != "--report-candidate-json" &&
             arg != "--report-groups-candidate-json" &&
             arg != "--histh-xml" && arg != "--histh-metadata-json" &&
             arg != "--histh-max-fps") {
            std::cerr << "unknown option: " << arg << '\n';
            usage(std::cerr);
            return 2;
        }
        if (i + 1 >= argc) {
            std::cerr << "missing value for " << arg << '\n';
            return 2;
        }
        const std::string value(argv[++i]);
        if (arg == "--width") {
            if (have_width || !parse_u32(value, width)) {
                std::cerr << "invalid or repeated --width\n";
                return 2;
            }
            have_width = true;
        } else if (arg == "--height") {
            if (have_height || !parse_u32(value, height)) {
                std::cerr << "invalid or repeated --height\n";
                return 2;
            }
            have_height = true;
        } else if (arg == "--fps") {
            if (have_fps || !parse_fps(value, fps)) {
                std::cerr << "invalid or repeated --fps (must be positive finite)\n";
                return 2;
            }
            have_fps = true;
        } else if (arg == "--engine-offset") {
            if (have_offset) {
                std::cerr << "repeated --engine-offset\n";
                return 2;
            }
            errno = 0;
            char* end = nullptr;
            engine_offset = std::strtod(value.c_str(), &end);
            if (errno != 0 || end != value.c_str() + value.size() ||
                !std::isfinite(engine_offset) || engine_offset < 0.0) {
                std::cerr << "invalid --engine-offset (must be finite and nonnegative)\n";
                return 2;
            }
            have_offset = true;
        } else if (arg == "--spectrum-output") {
            if (!spectrum_output.empty() || value.empty()) {
                std::cerr << "invalid or repeated --spectrum-output\n";
                return 2;
            }
            spectrum_output = value;
        } else if (arg == "--map-output") {
            if (!map_output.empty() || value.empty()) {
                std::cerr << "invalid or repeated --map-output\n";
                return 2;
            }
            map_output = value;
        } else if (arg == "--report-candidate-json") {
            if (!report_candidate_json.empty() || value.empty()) {
                std::cerr << "invalid or repeated --report-candidate-json\n";
                return 2;
            }
            report_candidate_json = value;
        } else if (arg == "--report-groups-candidate-json") {
            if (!report_groups_candidate_json.empty() || value.empty()) {
                std::cerr << "invalid or repeated --report-groups-candidate-json\n";
                return 2;
            }
            report_groups_candidate_json = value;
        } else if (arg == "--histh-xml") {
            if (!histh_xml.empty() || value.empty()) {
                std::cerr << "invalid or repeated --histh-xml\n";
                return 2;
            }
            histh_xml = value;
        } else if (arg == "--histh-metadata-json") {
            if (!histh_metadata_json.empty() || value.empty()) {
                std::cerr << "invalid or repeated --histh-metadata-json\n";
                return 2;
            }
            histh_metadata_json = value;
        } else if (arg == "--histh-max-fps") {
            if (have_histh_max_fps) {
                std::cerr << "repeated --histh-max-fps\n";
                return 2;
            }
            errno = 0;
            char* end = nullptr;
            const double parsed = std::strtod(value.c_str(), &end);
            if (value.empty() || errno != 0 || end != value.c_str() + value.size() ||
                !std::isfinite(parsed) || parsed < 0.0) {
                std::cerr << "invalid --histh-max-fps (must be finite and nonnegative)\n";
                return 2;
            }
            histh_max_fps = parsed;
            have_histh_max_fps = true;
        }
    }
    if (!have_width || !have_height || !have_fps) {
        std::cerr << "--width, --height and --fps are all required\n";
        usage(std::cerr);
        return 2;
    }
    if (!map_output.empty() && map_output == spectrum_output) {
        std::cerr << "--map-output and --spectrum-output must be different files\n";
        return 2;
    }
    if (!report_candidate_json.empty() &&
        (report_candidate_json == map_output || report_candidate_json == spectrum_output)) {
        std::cerr << "--report-candidate-json must differ from diagnostic outputs\n";
        return 2;
    }
    if (!report_groups_candidate_json.empty() &&
        (report_groups_candidate_json == map_output ||
         report_groups_candidate_json == spectrum_output ||
         report_groups_candidate_json == report_candidate_json)) {
        std::cerr << "--report-groups-candidate-json must differ from other outputs\n";
        return 2;
    }
    if (histh_xml.empty() != histh_metadata_json.empty() ||
        (!histh_xml.empty() && (histh_xml == histh_metadata_json ||
         histh_xml == map_output || histh_xml == spectrum_output ||
         histh_metadata_json == map_output || histh_metadata_json == spectrum_output))) {
        std::cerr << "--histh-xml and --histh-metadata-json must be a distinct pair\n";
        return 2;
    }
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 ||
        _setmode(_fileno(stdout), _O_BINARY) == -1) {
        std::cerr << "cannot switch standard streams to binary mode\n";
        return 3;
    }
#endif
    try {
        return run(width, height, fps, engine_offset, spectrum_output, map_output,
                   report_candidate_json, report_groups_candidate_json,
                   histh_xml, histh_metadata_json, histh_max_fps);
    } catch (const std::bad_alloc&) {
        std::cerr << "out of memory\n";
        return 4;
    } catch (const std::exception& error) {
        std::cerr << "portable driver rejected configuration or frame: "
                  << error.what() << '\n';
        return 2;
    }
}
