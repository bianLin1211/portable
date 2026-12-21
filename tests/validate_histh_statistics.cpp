#include "vibra/histh_statistics.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {

int failures = 0;

void check(bool condition, const char* label) {
    if (!condition) {
        std::printf("FAIL %s\n", label);
        ++failures;
    }
}

void check_close(float actual, float expected, const char* label) {
    const float scale = std::fmax(1.0f, std::fabs(expected));
    if (std::fabs(actual - expected) > scale * 1.0e-6f) {
        std::printf("FAIL %s actual=%.9g expected=%.9g\n", label, actual, expected);
        ++failures;
    }
}

}  // namespace

int main(int argc, char** argv) {
    using vibra::portable::HisthSummary;
    using vibra::portable::histh_weighted_summary;
    if (argc == 2 && std::strcmp(argv[1], "--stdin-tsv") == 0) {
        float fps = 0.0f;
        while (std::scanf("%f", &fps) == 1) {
            float counts[256] = {};
            for (float& count : counts) {
                if (std::scanf("%f", &count) != 1) {
                    std::fputs("short histogram row\n", stderr);
                    return 2;
                }
            }
            HisthSummary summary;
            if (!histh_weighted_summary(counts, 256, fps, summary)) {
                std::fputs("invalid histogram row\n", stderr);
                return 2;
            }
            std::printf("%.6f %.6f %.6f %d %.6f %.6f %.6f\n",
                        summary.mean_frequency, summary.variance, summary.sigma,
                        summary.peak_bin, summary.minimum_count,
                        summary.maximum_count, summary.total_count);
        }
        return std::ferror(stdin) ? 2 : 0;
    }
    if (argc != 1) {
        std::fputs("usage: validate_histh_statistics [--stdin-tsv]\n", stderr);
        return 2;
    }
    float counts[256] = {};
    HisthSummary result;
    check(!histh_weighted_summary(nullptr, 256, 4.92341375f, result), "null input");
    check(!histh_weighted_summary(counts, 256, 4.92341375f, result), "zero mass");
    counts[0] = 1.0f;
    check(!histh_weighted_summary(counts, 1, 4.92341375f, result), "single bin");
    check(!histh_weighted_summary(counts, 256, 0.0f, result), "zero fps");
    counts[1] = -1.0f;
    check(!histh_weighted_summary(counts, 256, 4.92341375f, result), "negative count");
    counts[1] = std::numeric_limits<float>::quiet_NaN();
    check(!histh_weighted_summary(counts, 256, 4.92341375f, result), "nan count");

    std::memset(counts, 0, sizeof counts);
    counts[0] = counts[255] = 1.0f;
    check(histh_weighted_summary(counts, 256, 5.0f, result), "symmetric endpoints");
    check_close(result.mean_frequency, 2.5f, "symmetric mean");
    check_close(result.variance, 6.25f, "symmetric variance");
    check_close(result.sigma, 2.5f, "symmetric sigma");
    check(result.peak_bin == 0, "first tied peak");
    check_close(result.total_count, 2.0f, "endpoint sum");

    counts[0] = 0.0f;
    counts[255] = 3.0f;
    check(histh_weighted_summary(counts, 256, 5.0f, result), "endpoint delta");
    check_close(result.mean_frequency, 5.0f, "endpoint mean");
    check(result.variance == 0.0f && result.sigma == 0.0f, "zero endpoint variance");
    check(result.peak_bin == 255, "later unique peak");
    check(result.minimum_count == 0.0f && result.maximum_count == 3.0f, "count extrema");

    if (failures != 0) return 1;
    std::puts("OK vibra.histh-statistics-vectors/v1");
    return 0;
}
