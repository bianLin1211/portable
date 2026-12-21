#include "vibra/f1x.hpp"

#include <cmath>
#include <limits>

namespace vibra::portable {
namespace {

// Keep each scalar operation at float32 precision. In particular, do not let
// the compiler contract the contrast multiply and the later product into FMA.
inline float add_f32(float a, float b) noexcept { volatile float r = a + b; return r; }
inline float sub_f32(float a, float b) noexcept { volatile float r = a - b; return r; }
inline float mul_f32(float a, float b) noexcept { volatile float r = a * b; return r; }
inline float div_f32(float a, float b) noexcept { volatile float r = a / b; return r; }

float reduce_lanes(const float (&lane)[8]) noexcept {
    // Same horizontal tree as the native worker:
    // ((lane0+lane4)+(lane2+lane6)) + ((lane1+lane5)+(lane3+lane7)).
    const float a0 = add_f32(lane[0], lane[4]);
    const float a1 = add_f32(lane[1], lane[5]);
    const float a2 = add_f32(lane[2], lane[6]);
    const float a3 = add_f32(lane[3], lane[7]);
    return add_f32(add_f32(a0, a2), add_f32(a1, a3));
}

bool mapped_is_valid(const F1xMappedOutputs* mapped) noexcept {
    if (mapped == nullptr) return true;
    if (mapped->respond_output == nullptr && mapped->alive_output == nullptr) return true;
    return mapped->lut != nullptr;
}

std::uint32_t mapped_lut_index(float processed) noexcept {
    // Native vcvtps2dq rounds to nearest even (default MXCSR). Work in
    // binary32 explicitly rather than depending on the caller's rounding mode.
    // NaN is replaced by the native clamp before conversion.
    const float limited = processed <= 255.0f ? processed : 255.0f;
    if (limited != limited) return 255u;
    if (limited <= 0.0f) return 0u;
    unsigned index = static_cast<unsigned>(limited);
    const float fraction = sub_f32(limited, static_cast<float>(index));
    if (fraction > 0.5f || (fraction == 0.5f && (index & 1u) != 0)) ++index;
    return index > 255u ? 255u : index;
}

void write_mapped_lanes(const F1xMappedOutputs* mapped, std::ptrdiff_t at,
                        float processed, bool alive) noexcept {
    if (mapped == nullptr) return;
    if (mapped->respond_output != nullptr) {
        mapped->respond_output[at] = mapped->lut[mapped_lut_index(processed)];
    }
    if (mapped->alive_output != nullptr) {
        mapped->alive_output[at] = mapped->lut[alive ? 255u : 0u];
    }
}

}  // namespace

bool f1x_statistics(const float* current, float* previous,
                    std::size_t width, std::size_t height,
                    F1xStatistics& output,
                    const F1xMappedOutputs* mapped) noexcept {
    return f1x_statistics_observed(current, previous, width, height, output,
                                   mapped, nullptr, nullptr);
}

bool f1x_statistics_observed(const float* current, float* previous,
                             std::size_t width, std::size_t height,
                             F1xStatistics& output,
                             const F1xMappedOutputs* mapped,
                             F1xLaneObserver observer, void* context) noexcept {
    output = F1xStatistics{};
    const std::size_t maxDimension =
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    if (current == nullptr || previous == nullptr || !mapped_is_valid(mapped) ||
        width < 8 || (width % 8) != 0 || height < 5 ||
        width > maxDimension || height > maxDimension ||
        width > std::numeric_limits<std::size_t>::max() / height ||
        width * height > std::numeric_limits<std::size_t>::max() / sizeof(float)) {
        return false;
    }

    float sumCurrent[8] = {};
    float sumRespond[8] = {};
    float sumAlive[8] = {};
    float sumCentral[8] = {};
    float sumPeripheral[8] = {};
    std::uint32_t centralVectors = 0;
    std::uint32_t peripheralVectors = 0;
    std::uint32_t respondLanes = 0;
    std::uint32_t evaluatedLanes = 0;
    const std::size_t centralBegin = width / 4;
    const std::size_t centralEnd = 3 * centralBegin;
    const std::size_t lastRow = height - 2;
    const std::ptrdiff_t rowWidth = static_cast<std::ptrdiff_t>(width);

    for (std::size_t y = 2; y < lastRow; ++y) {
        for (std::size_t x = 0; x < width; x += 8) {
            const bool central = x >= centralBegin && x < centralEnd;
            for (std::size_t j = 0; j < 8; ++j) {
                const std::ptrdiff_t at =
                    static_cast<std::ptrdiff_t>(y * width + x + j);
                const float cur = current[at];
                sumCurrent[j] = add_f32(sumCurrent[j], cur);

                const float diff = std::fabs(sub_f32(cur, previous[at]));
                previous[at] = cur;
                const float filtered = 8.0f <= diff ? diff : 0.0f;

                // Reads cross row boundaries exactly like flat native loads.
                float minValue = current[at - rowWidth - 1];
                float maxValue = minValue;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dy == -1 && dx == -1) continue;
                        const float sample = current[at + dy * rowWidth + dx];
                        if (sample < minValue) minValue = sample;
                        if (sample > maxValue) maxValue = sample;
                    }
                }
                const float lowReach = sub_f32(cur, minValue);
                const float highReach = sub_f32(maxValue, cur);
                const float deviation = highReach > lowReach ? highReach : lowReach;
                const float factor = mul_f32(deviation, 4.0f);
                const float selected = factor <= 255.0f ? factor : 255.0f;
                const float contrast = div_f32(sub_f32(255.0f, selected), 255.0f);
                const float processed = mul_f32(contrast, filtered);
                const float aliveUnit = processed != 0.0f ? 1.0f : 0.0f;

                sumRespond[j] = add_f32(sumRespond[j], processed);
                sumAlive[j] = add_f32(sumAlive[j], aliveUnit);
                write_mapped_lanes(mapped, at, processed, processed != 0.0f);
                if (observer != nullptr) {
                    F1xLaneObservation lane{};
                    lane.current_luma = cur;
                    lane.processed_respond = processed;
                    lane.x = x + j;
                    lane.y = y;
                    observer(context, lane);
                }
                if (central) {
                    sumCentral[j] = add_f32(sumCentral[j], aliveUnit);
                } else {
                    sumPeripheral[j] = add_f32(sumPeripheral[j], aliveUnit);
                }
            }
            respondLanes += 8;
            evaluatedLanes += 8;
            if (central) {
                ++centralVectors;
            } else {
                ++peripheralVectors;
            }
        }
    }

    output.sum_current = reduce_lanes(sumCurrent);
    output.sum_respond = reduce_lanes(sumRespond);
    output.sum_alive = reduce_lanes(sumAlive);
    output.sum_central = reduce_lanes(sumCentral);
    output.sum_peripheral = reduce_lanes(sumPeripheral);
    output.central_vectors = centralVectors == 0 ? 1u : centralVectors;
    output.peripheral_vectors = peripheralVectors == 0 ? 1u : peripheralVectors;
    output.respond_lanes = respondLanes;
    output.evaluated_lanes = evaluatedLanes;
    return true;
}

float f1x_ratio(const F1xStatistics& statistics) noexcept {
    if (statistics.evaluated_lanes == 0) return 0.0f;
    return div_f32(statistics.sum_alive,
                   static_cast<float>(statistics.evaluated_lanes));
}

}  // namespace vibra::portable
