#include "vibra/f6f9_report_groups_candidate.hpp"

#include <array>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>

using vibra::portable::F6F9ReportGroupsAccumulator;
using vibra::portable::ReportGroupsCandidate;

namespace {
int failures = 0;
std::uint32_t bits(float value) {
    std::uint32_t result = 0;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}
void check(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << message << '\n';
    }
}
void check_bits(float actual, std::uint32_t expected, const char* message) {
    check(bits(actual) == expected, message);
}
struct GroupExpectation {
    std::uint32_t raw_f6_mean, raw_f6_sigma, raw_f6_median;
    std::uint32_t raw_f9_mean, raw_f9_sigma;
    std::uint32_t f6_m, f6_s, f6_vi, f9_m, f9_s, f9_vi;
    std::size_t first, count;
};
constexpr std::array<std::uint32_t, 28> kRawF6 = {
    0x3d945d04u,0x3d93b908u,0x3d934247u,0x3d91887eu,0x3d920b76u,0x3d91c7feu,
    0x3d91f767u,0x3d9398ecu,0x3d9365f6u,0x3d930058u,0x3d914552u,0x3d91c8d9u,
    0x3d91e41fu,0x3d91f3c3u,0x3d93b0c3u,0x3d93acdfu,0x3d9356c1u,0x3d91c483u,
    0x3d91bde3u,0x3d91b611u,0x3d91dc8fu,0x3d93b1c5u,0x3d938dfbu,0x3d931503u,
    0x3d9152e3u,0x3d919b8fu,0x3d91e3e1u,0x3d91872bu};
constexpr std::array<std::uint32_t, 28> kRawF9 = {
    0x3b96636cu,0x3b98016cu,0x3b94fe87u,0x3b91b431u,0x3b8ec38cu,0x3b8cde66u,
    0x3b8cd8beu,0x3b9131b0u,0x3b92048cu,0x3b8f0a13u,0x3b8d83a2u,0x3b8a5db0u,
    0x3b8866e7u,0x3b8857beu,0x3b8e830eu,0x3b912f33u,0x3b8f902eu,0x3b8ed903u,
    0x3b8d3ee2u,0x3b8c6f98u,0x3b8bd75au,0x3b934d9du,0x3b95f80au,0x3b938185u,
    0x3b8dd3c8u,0x3b8ae520u,0x3b89282du,0x3b8930f1u};
constexpr GroupExpectation kExpected[3] = {
    {0x3d92804fu,0x39ef455du,0x3d91f595u,0x3b8eff52u,0x3908d9d9u,
     0x3d91f595u,0x39ef455du,0x3bd1d48du,0x3b958b5au,0x3908d9d9u,0x3cea4548u,0,28},
    {0x3d928a5au,0x39f11e88u,0x3d92016eu,0x3b8f75e5u,0x3916bd07u,
     0x3d92016eu,0x39f11e88u,0x3bd36257u,0x3b96b315u,0x3916bd07u,0x3d000873u,0,14},
    {0x3d927643u,0x39ecfb96u,0x3d91e038u,0x3b8e88bfu,0x38ef1f7au,
     0x3d91e038u,0x39ecfb96u,0x3bcff149u,0x3b941d3eu,0x38ef1f7au,0x3ccea649u,14,14}};
float float_from_bits(std::uint32_t value) {
    float result = 0.0f;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}
ReportGroupsCandidate native_pair_fixture() {
    F6F9ReportGroupsAccumulator accumulator;
    for (std::size_t i = 0; i < kRawF6.size(); ++i) {
        accumulator.add_published(float_from_bits(kRawF6[i]), float_from_bits(kRawF9[i]));
    }
    return accumulator.finish();
}
std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
}  // namespace

int main() {
    const char* json_path = "validate_report_groups_candidate.tmp.json";
    const auto native = native_pair_fixture();
    check(native.available, "native paired arithmetic fixture is available");
    check(native.published_rows == 28 && native.prepared_sample_pairs == 28 &&
              native.leading_zero_pairs_dropped == 0 && native.reason.empty(),
          "native counts and no unavailable reason");
    if (native.available) {
        for (std::size_t g = 0; g < native.groups.size(); ++g) {
            const auto& actual = native.groups[g];
            const auto& expected = kExpected[g];
            check_bits(actual.raw_f6.mean, expected.raw_f6_mean, "raw F6 mean bits");
            check_bits(actual.raw_f6.population_sigma, expected.raw_f6_sigma, "raw F6 sigma bits");
            check_bits(actual.raw_f6.median, expected.raw_f6_median, "raw F6 median bits");
            check_bits(actual.raw_f9.mean, expected.raw_f9_mean, "raw F9 mean bits");
            check_bits(actual.raw_f9.population_sigma, expected.raw_f9_sigma, "raw F9 sigma bits");
            check_bits(actual.f6_m, expected.f6_m, "F6 M bits");
            check_bits(actual.f6_s, expected.f6_s, "F6 S bits");
            check_bits(actual.f6_vi, expected.f6_vi, "F6 Vi bits");
            check_bits(actual.f9_m, expected.f9_m, "F9 M bits");
            check_bits(actual.f9_s, expected.f9_s, "F9 S bits");
            check_bits(actual.f9_vi, expected.f9_vi, "F9 Vi bits");
            check(actual.first_chronological_index == expected.first && actual.count == expected.count,
                  "group selections");
        }
        for (std::size_t i = 0; i < 28; ++i) {
            check_bits(native.selected_f6[i], kRawF6[i], "selected F6 raw order");
            check_bits(native.selected_f9[i], kRawF9[i], "selected F9 raw order");
        }
        check(vibra::portable::write_report_groups_candidate_json(native, json_path),
              "write available candidate JSON");
        const std::string json = read_file(json_path);
        std::remove(json_path);
        check(json.find("\"schema\":\"vibra.portable-report-groups-candidate/v1\"") != std::string::npos,
              "candidate schema");
        check(json.find("\"status\":\"available\"") != std::string::npos &&
                  json.find("\"native_compatible\":false") != std::string::npos,
              "available non-native marker");
        check(json.find("\"F9\":{\"M\":{\"value\":0.0045637311413884163") != std::string::npos,
              "JSON decimal promoted value and object nesting");
        check(json.find("\"binary32_bits\":\"0x3B958B5A\"") != std::string::npos &&
                  json.find("\"first_chronological_index\":14,\"count\":14") != std::string::npos,
              "JSON bits and group selection");
        check(json.find("<M") == std::string::npos && json.find("histH") == std::string::npos,
              "candidate is not XML");
    }

    F6F9ReportGroupsAccumulator shifted;
    shifted.add_published(0.125f, 0.25f);
    for (std::size_t i = 0; i < kRawF6.size(); ++i) {
        shifted.add_published(float_from_bits(kRawF6[i]), float_from_bits(kRawF9[i]));
    }
    const auto tail = shifted.finish();
    check(tail.available && tail.prepared_sample_pairs == 29 && tail.published_rows == 29,
          "29th positive pair keeps a sliding 28-pair window");
    if (tail.available) {
        for (std::size_t i = 0; i < 28; ++i) {
            check_bits(tail.selected_f6[i], kRawF6[i], "older positive pair dropped from F6 selection");
            check_bits(tail.selected_f9[i], kRawF9[i], "older positive pair dropped from F9 selection");
        }
        check_bits(tail.groups[0].f6_m, kExpected[0].f6_m, "older pair does not affect native arithmetic");
        check_bits(tail.groups[0].f9_vi, kExpected[0].f9_vi, "older pair does not affect F9 Vi");
    }

    F6F9ReportGroupsAccumulator replay;
    replay.add_published(-0.0f, 0.0f);
    replay.add_published(0.0f, 0.5f);
    for (std::size_t i = 0; i < kRawF6.size(); ++i) {
        replay.add_published(float_from_bits(kRawF6[i]), float_from_bits(kRawF9[i]));
    }
    const auto after_zero = replay.finish();
    check(after_zero.available && after_zero.published_rows == 30 &&
              after_zero.leading_zero_pairs_dropped == 2 && after_zero.prepared_sample_pairs == 28,
          "leading all-zero and partial-zero warm-up pairs ignored");
    check(native.available, "native repeated fixture baseline");
    F6F9ReportGroupsAccumulator retaining;
    retaining.add_published(float_from_bits(kRawF6[0]), float_from_bits(kRawF9[0]));
    for (std::size_t i = 0; i + 1 < kRawF6.size(); ++i) {
        retaining.add_published(float_from_bits(kRawF6[i]), float_from_bits(kRawF9[i]));
    }
    const auto with_duplicate = retaining.finish();
    check(with_duplicate.available && with_duplicate.prepared_sample_pairs == 28,
          "repeat positive pairs are retained rather than collapsed");
    if (with_duplicate.available) {
        check_bits(with_duplicate.selected_f6[0], kRawF6[0], "repeat occupies first position");
        check_bits(with_duplicate.selected_f6[1], kRawF6[0], "identical pair occupies second position");
        check_bits(with_duplicate.selected_f6[2], kRawF6[1], "following raw value shifts by one");
        check(bits(with_duplicate.groups[0].raw_f6.population_sigma) !=
                  bits(native.groups[0].raw_f6.population_sigma),
              "repeated native raw sample changes window arithmetic");
    }
    F6F9ReportGroupsAccumulator duplicate;
    duplicate.add_published(0.125f, 0.25f);
    duplicate.add_published(0.125f, 0.25f);
    const auto two = duplicate.finish();
    check(!two.available && two.published_rows == 2 && two.prepared_sample_pairs == 2 &&
              two.reason == "fewer than 28 positive paired readings",
          "shorter history is unavailable with counts and does not fill zeros");

    F6F9ReportGroupsAccumulator alternating;
    for (int i = 0; i < 28; ++i) alternating.add_published(i % 2 ? 9.0f : 1.0f, i % 2 ? 9.0f : 1.0f);
    const auto saturated = alternating.finish();
    check(saturated.available, "alternating fixture available");
    if (saturated.available) {
        check_bits(saturated.groups[0].f6_m, 0x40a00000u, "alternating raw median 5");
        check_bits(saturated.groups[0].f6_s, 0x40800000u, "alternating population sigma 4");
        check_bits(saturated.groups[0].f6_vi, 0x3f4ccccdu, "alternating F6 Vi 0.8");
        check_bits(saturated.groups[0].f9_m, 0x3f800000u, "F9.M min(binary32(10*S),1) saturates at one");
        check_bits(saturated.groups[0].f9_s, 0x40800000u, "F9.S remains own raw F9 sigma");
        check_bits(saturated.groups[0].f9_vi, 0x40800000u, "F9.Vi is S / saturated M");
    }

    auto failure = [](F6F9ReportGroupsAccumulator& accumulator, const char* reason) {
        const auto result = accumulator.finish();
        check(!result.available && result.reason == reason && result.published_rows >= 1,
              "unavailable reason and row count");
        return result;
    };
    F6F9ReportGroupsAccumulator trailing;
    trailing.add_published(0.125f, 0.25f);
    trailing.add_published(0.125f, 0.0f);
    const auto trailing_zero = failure(trailing, "non-leading zero in f6 or f9 has unknown lifecycle");
    check(trailing_zero.published_rows == 2 && trailing_zero.prepared_sample_pairs == 1 &&
              trailing_zero.leading_zero_pairs_dropped == 0,
          "trailing zero is not silently discarded");
    trailing.add_published(0.125f, 0.25f);
    check(trailing.finish().published_rows == 2, "accumulator stays failed after zero");
    F6F9ReportGroupsAccumulator negative;
    negative.add_published(-0.1f, 0.2f);
    failure(negative, "published f6 or f9 is negative");
    F6F9ReportGroupsAccumulator nonfinite;
    nonfinite.add_published(std::numeric_limits<float>::quiet_NaN(), 0.2f);
    failure(nonfinite, "published f6 or f9 is not finite");
    F6F9ReportGroupsAccumulator infinity;
    infinity.add_published(0.2f, std::numeric_limits<float>::infinity());
    const auto inf_result = failure(infinity, "published f6 or f9 is not finite");
    check(vibra::portable::write_report_groups_candidate_json(inf_result, json_path),
          "write unavailable candidate JSON");
    const std::string unavailable = read_file(json_path);
    std::remove(json_path);
    check(unavailable.find("\"status\":\"unavailable\"") != std::string::npos &&
              unavailable.find("\"groups\":null") != std::string::npos &&
              unavailable.find("\"native_compatible\":false") != std::string::npos &&
              unavailable.find("\"reason\":\"published f6 or f9 is not finite\"") != std::string::npos,
          "unavailable JSON has explicit null groups and reason");
    if (failures != 0) {
        std::cerr << "FAILED report groups candidate tests=" << failures << '\n';
        return 1;
    }
    std::cout << "PASS report_groups_candidate three_groups=3 f9_m_raw_bits=0x3b958b5a"
                 " saturation_bits=0x3f800000 native_compatible=false\n";
    return 0;
}
