#include "vibra/c_api.h"

#include "vibra/default_stream.hpp"
#include "vibra/frame.hpp"
#include "vibra/frame_spectrum.hpp"
#include "vibra/timed_default_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>

struct vibra_c_default_stream {
    explicit vibra_c_default_stream(std::uint32_t width, std::uint32_t height)
        : value(width, height) {}
    explicit vibra_c_default_stream(
        const vibra::portable::DefaultStreamAnalyzer& snapshot)
        : value(snapshot) {}
    vibra::portable::DefaultStreamAnalyzer value;
};

struct vibra_c_timed_stream {
    vibra_c_timed_stream(std::uint32_t width, std::uint32_t height,
                         double counter_frequency,
                         double baseline_counter_seconds)
        : value(width, height, counter_frequency, baseline_counter_seconds) {}
    explicit vibra_c_timed_stream(
        const vibra::portable::TimedDefaultStreamAnalyzer& snapshot)
        : value(snapshot) {}
    vibra::portable::TimedDefaultStreamAnalyzer value;
};

namespace {

using vibra::portable::Bgr24Frame;
using vibra::portable::DefaultStreamFrame;
using vibra::portable::FrameSpectrum128;

std::uint32_t geometry_error(std::uint32_t width,
                             std::uint32_t height) noexcept {
    if (width < 8u || width % 8u != 0u || height < 5u) {
        return VIBRA_C_INVALID_GEOMETRY;
    }
    const std::uint64_t pixels =
        static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
    if (pixels > static_cast<std::uint64_t>(
                     std::numeric_limits<std::size_t>::max() / 3u)) {
        return VIBRA_C_INVALID_GEOMETRY;
    }
    return VIBRA_C_OK;
}

std::size_t expected_bytes(std::uint32_t width, std::uint32_t height) noexcept {
    return static_cast<std::size_t>(
        static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) *
        3u);
}

void fill_stream_result(const DefaultStreamFrame& source,
                        vibra_stream_result& destination) noexcept {
    std::memset(&destination, 0, sizeof destination);
    destination.struct_size = sizeof destination;
    destination.frame_index = source.frame_index;
    destination.sum_current = source.f1x.sum_current;
    destination.sum_respond = source.f1x.sum_respond;
    destination.sum_alive = source.f1x.sum_alive;
    destination.sum_central = source.f1x.sum_central;
    destination.sum_peripheral = source.f1x.sum_peripheral;
    destination.central_vectors = source.f1x.central_vectors;
    destination.peripheral_vectors = source.f1x.peripheral_vectors;
    destination.respond_lanes = source.f1x.respond_lanes;
    destination.evaluated_lanes = source.f1x.evaluated_lanes;
    destination.f1x_ratio = source.f1x_ratio;
    destination.f1x_delta = source.f1x_delta;
    destination.mean_current = source.mean_current;
    destination.mean_respond = source.mean_respond;
    if (source.period_publication.has_value()) {
        destination.has_period_publication = 1u;
        destination.period_f6 = source.period_publication->f6;
        destination.period_f7 = source.period_publication->f7;
        destination.period_f8 = source.period_publication->f8;
        destination.period_f9 = source.period_publication->f9;
    }
    destination.f1x_history_releases =
        static_cast<std::uint64_t>(source.f1x_history_releases);
}

void fill_spectrum_result(const FrameSpectrum128& source,
                          vibra_spectrum_result& destination) noexcept {
    std::memset(&destination, 0, sizeof destination);
    destination.struct_size = sizeof destination;
    for (std::size_t i = 0; i < 64u; ++i) {
        destination.normalized_magnitude[i] = source.normalized_magnitude[i];
    }
    destination.f5x = source.tension.f5x;
    destination.high_to_low_ratio = source.tension.high_to_low_ratio;
    for (std::size_t i = 0; i < 256u; ++i) {
        destination.histogram_normalized[i] =
            source.histogram.normalized[i];
        destination.histogram_permille[i] =
            source.histogram.scaled_permille[i];
    }
}

// The 42 name-mangled exports read with dumpbin /exports from the reference
// Windows x64 ViEngineExAPI.dll.  Order is its one-based export ordinal.
const char* const kNativeExports[] = {
    "??0CViEngineExAPI@@QEAA@AEBV0@@Z",
    "??0CViEngineExAPI@@QEAA@XZ",
    "??1CViEngineExAPI@@QEAA@XZ",
    "??4CViEngineExAPI@@QEAAAEAV0@AEBV0@@Z",
    "??_7CViEngineExAPI@@6B@",
    "?GetBasePath@CViEngineExAPI@@UEAA_NPEA_WH@Z",
    "?GetConfigBase@CViEngineExAPI@@QEAAPEB_WXZ",
    "?GetItemBasePath@CViEngineExAPI@@UEAA_NHPEA_WH@Z",
    "?GetLicense@CViEngineExAPI@@QEAAPEB_WPEB_W@Z",
    "?GetSessionFilePath@CViEngineExAPI@@UEAA_NPEB_WPEA_WH@Z",
    "?GetVarF1@CViEngineExAPI@@UEAAMHHH@Z",
    "?GetVarF1@CViEngineExAPI@@UEAAMPEB_WHH@Z",
    "?GetVarI1@CViEngineExAPI@@UEAAHHHH@Z",
    "?GetVarI1@CViEngineExAPI@@UEAAHPEB_WHH@Z",
    "?GetVarStr@CViEngineExAPI@@UEAAPEB_WHHH@Z",
    "?GetVarStr@CViEngineExAPI@@UEAAPEB_WPEB_WHH@Z",
    "?Id2Tag@CViEngineExAPI@@UEAAPEB_WH@Z",
    "?IsSessionStarted@CViEngineExAPI@@UEAA_NXZ",
    "?NewItemName@CViEngineExAPI@@UEAA_NPEB_WPEA_WH@Z",
    "?OnNewVar@CViEngineExAPI@@UEAAXHH@Z",
    "?OnSessionAbort@CViEngineExAPI@@UEAAXXZ",
    "?OnSessionClosed@CViEngineExAPI@@UEAAXPEB_W@Z",
    "?OnSessionStart@CViEngineExAPI@@UEAA_NXZ",
    "?OnSessionStopped@CViEngineExAPI@@UEAAXPEB_W@Z",
    "?OnVideoFrame@CViEngineExAPI@@UEAAHNPEAEJPEAX@Z",
    "?OpenDocument@CViEngineExAPI@@UEAAHPEB_W@Z",
    "?PutVar@CViEngineExAPI@@UEAAXHHHH@Z",
    "?PutVar@CViEngineExAPI@@UEAAXHPEB_WHH@Z",
    "?PutVar@CViEngineExAPI@@UEAAXMHHH@Z",
    "?PutVar@CViEngineExAPI@@UEAAXMPEB_WHH@Z",
    "?PutVar@CViEngineExAPI@@UEAAXPEB_W0HH@Z",
    "?PutVar@CViEngineExAPI@@UEAAXPEB_WHHH@Z",
    "?Start@CViEngineExAPI@@UEAA_NXZ",
    "?Stop@CViEngineExAPI@@UEAAXXZ",
    "?Tag2Id@CViEngineExAPI@@UEAAHPEB_W@Z",
    "??WriteFile@CViEngineExAPI@@UEAA_NPEB_WPEBXH_N@Z",
    "?__autoclassinit2@CViEngineExAPI@@QEAAX_K@Z",
    "?canWrite@CViEngineExAPI@@UEAA_NPEB_W@Z",
    "?menuAction@CViEngineExAPI@@UEAAXH@Z",
    "?menuAction@CViEngineExAPI@@UEAAXPEB_W@Z",
    "?menuStatus@CViEngineExAPI@@UEAAXHAEAH0@Z",
    "?menuStatus@CViEngineExAPI@@UEAAXPEB_WAEAH1@Z",
};

constexpr std::uint32_t kNativeExportCount =
    static_cast<std::uint32_t>(sizeof(kNativeExports) /
                               sizeof(kNativeExports[0]));
static_assert(kNativeExportCount == 42u, "reference export inventory changed");

} // namespace

uint32_t VIBRA_C_CALL vibra_c_abi_version(void) {
    return VIBRA_C_ABI_VERSION;
}

const char* VIBRA_C_CALL vibra_c_status_name(uint32_t status) {
    switch (status) {
    case VIBRA_C_OK: return "ok";
    case VIBRA_C_INVALID_ARGUMENT: return "invalid_argument";
    case VIBRA_C_INVALID_GEOMETRY: return "invalid_geometry";
    case VIBRA_C_INVALID_FRAME_SIZE: return "invalid_frame_size";
    case VIBRA_C_REJECTED_TIMESTAMP: return "rejected_timestamp";
    case VIBRA_C_NOT_READY: return "not_ready";
    case VIBRA_C_BUFFER_SIZE_MISMATCH: return "buffer_size_mismatch";
    case VIBRA_C_OUT_OF_MEMORY: return "out_of_memory";
    case VIBRA_C_UNSUPPORTED: return "unsupported";
    case VIBRA_C_INTERNAL_ERROR: return "internal_error";
    default: return "unknown";
    }
}

uint32_t VIBRA_C_CALL vibra_c_default_stream_create(
    uint32_t width, uint32_t height, vibra_c_default_stream** out_handle) {
    if (out_handle == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    *out_handle = nullptr;
    const std::uint32_t geometry = geometry_error(width, height);
    if (geometry != VIBRA_C_OK) {
        return geometry;
    }
    try {
        *out_handle = new vibra_c_default_stream(width, height);
        return VIBRA_C_OK;
    } catch (const std::bad_alloc&) {
        return VIBRA_C_OUT_OF_MEMORY;
    } catch (const std::invalid_argument&) {
        return VIBRA_C_INVALID_GEOMETRY;
    } catch (...) {
        return VIBRA_C_INTERNAL_ERROR;
    }
}

uint32_t VIBRA_C_CALL vibra_c_default_stream_clone(
    const vibra_c_default_stream* handle, vibra_c_default_stream** out_handle) {
    if (out_handle != nullptr) {
        *out_handle = nullptr;
    }
    if (handle == nullptr || out_handle == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    try {
        *out_handle = new vibra_c_default_stream(handle->value);
        return VIBRA_C_OK;
    } catch (const std::bad_alloc&) {
        return VIBRA_C_OUT_OF_MEMORY;
    } catch (...) {
        return VIBRA_C_INTERNAL_ERROR;
    }
}

uint32_t VIBRA_C_CALL vibra_c_default_stream_destroy(
    vibra_c_default_stream* handle) {
    delete handle;
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_default_stream_reset(
    vibra_c_default_stream* handle) {
    if (handle == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    handle->value.reset();
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_default_stream_frame_count(
    const vibra_c_default_stream* handle, uint64_t* out_frame_count) {
    if (handle == nullptr || out_frame_count == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    *out_frame_count =
        static_cast<std::uint64_t>(handle->value.frame_count());
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_default_stream_push(
    vibra_c_default_stream* handle, const uint8_t* bgr24_pixels,
    size_t pixel_bytes, double elapsed_seconds, vibra_stream_result* result) {
    if (handle == nullptr || bgr24_pixels == nullptr || result == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    if (result->struct_size != sizeof(vibra_stream_result)) {
        return VIBRA_C_BUFFER_SIZE_MISMATCH;
    }
    if (pixel_bytes !=
        expected_bytes(handle->value.width(), handle->value.height())) {
        return VIBRA_C_INVALID_FRAME_SIZE;
    }
    try {
        const auto frame = Bgr24Frame::copy(
            bgr24_pixels, pixel_bytes, handle->value.width(),
            handle->value.height());
        if (!frame.has_value()) {
            return VIBRA_C_INVALID_FRAME_SIZE;
        }
        const auto published = handle->value.push(*frame, elapsed_seconds);
        if (!published.has_value()) {
            return VIBRA_C_REJECTED_TIMESTAMP;
        }
        vibra_stream_result replacement{};
        fill_stream_result(*published, replacement);
        *result = replacement;
        return VIBRA_C_OK;
    } catch (const std::bad_alloc&) {
        return VIBRA_C_OUT_OF_MEMORY;
    } catch (const std::invalid_argument&) {
        return VIBRA_C_INVALID_FRAME_SIZE;
    } catch (...) {
        return VIBRA_C_INTERNAL_ERROR;
    }
}

uint32_t VIBRA_C_CALL vibra_c_default_stream_spectrum(
    const vibra_c_default_stream* handle, vibra_spectrum_result* result) {
    if (handle == nullptr || result == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    if (result->struct_size != sizeof(vibra_spectrum_result)) {
        return VIBRA_C_BUFFER_SIZE_MISMATCH;
    }
    FrameSpectrum128 spectrum{};
    if (!handle->value.analyze_spectrum(spectrum)) {
        return VIBRA_C_NOT_READY;
    }
    vibra_spectrum_result replacement{};
    fill_spectrum_result(spectrum, replacement);
    *result = replacement;
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_create(
    uint32_t width, uint32_t height, double counter_frequency,
    double baseline_counter_seconds, vibra_c_timed_stream** out_handle) {
    if (out_handle == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    *out_handle = nullptr;
    const std::uint32_t geometry = geometry_error(width, height);
    if (geometry != VIBRA_C_OK) {
        return geometry;
    }
    try {
        *out_handle = new vibra_c_timed_stream(
            width, height, counter_frequency, baseline_counter_seconds);
        return VIBRA_C_OK;
    } catch (const std::bad_alloc&) {
        return VIBRA_C_OUT_OF_MEMORY;
    } catch (const std::invalid_argument&) {
        return VIBRA_C_INVALID_ARGUMENT;
    } catch (...) {
        return VIBRA_C_INTERNAL_ERROR;
    }
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_clone(
    const vibra_c_timed_stream* handle, vibra_c_timed_stream** out_handle) {
    if (out_handle != nullptr) {
        *out_handle = nullptr;
    }
    if (handle == nullptr || out_handle == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    try {
        *out_handle = new vibra_c_timed_stream(handle->value);
        return VIBRA_C_OK;
    } catch (const std::bad_alloc&) {
        return VIBRA_C_OUT_OF_MEMORY;
    } catch (...) {
        return VIBRA_C_INTERNAL_ERROR;
    }
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_destroy(
    vibra_c_timed_stream* handle) {
    delete handle;
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_start_engine(
    vibra_c_timed_stream* handle, int64_t startup_counter_ticks,
    double startup_timestamp) {
    if (handle == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    return handle->value.start_engine(startup_counter_ticks,
                                      startup_timestamp)
               ? VIBRA_C_OK
               : VIBRA_C_REJECTED_TIMESTAMP;
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_reset(
    vibra_c_timed_stream* handle) {
    if (handle == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    handle->value.reset();
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_frame_count(
    const vibra_c_timed_stream* handle, uint64_t* out_frame_count) {
    if (handle == nullptr || out_frame_count == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    *out_frame_count =
        static_cast<std::uint64_t>(handle->value.frame_count());
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_push(
    vibra_c_timed_stream* handle, const uint8_t* bgr24_pixels,
    size_t pixel_bytes, int64_t counter_ticks, double frame_timestamp,
    vibra_stream_result* result) {
    if (handle == nullptr || bgr24_pixels == nullptr || result == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    if (result->struct_size != sizeof(vibra_stream_result)) {
        return VIBRA_C_BUFFER_SIZE_MISMATCH;
    }
    if (pixel_bytes !=
        expected_bytes(handle->value.width(), handle->value.height())) {
        return VIBRA_C_INVALID_FRAME_SIZE;
    }
    try {
        const auto frame = Bgr24Frame::copy(
            bgr24_pixels, pixel_bytes, handle->value.width(),
            handle->value.height());
        if (!frame.has_value()) {
            return VIBRA_C_INVALID_FRAME_SIZE;
        }
        const auto published =
            handle->value.push(*frame, counter_ticks, frame_timestamp);
        if (!published.has_value()) {
            return VIBRA_C_REJECTED_TIMESTAMP;
        }
        vibra_stream_result replacement{};
        fill_stream_result(*published, replacement);
        *result = replacement;
        return VIBRA_C_OK;
    } catch (const std::bad_alloc&) {
        return VIBRA_C_OUT_OF_MEMORY;
    } catch (const std::invalid_argument&) {
        return VIBRA_C_INVALID_FRAME_SIZE;
    } catch (...) {
        return VIBRA_C_INTERNAL_ERROR;
    }
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_spectrum(
    const vibra_c_timed_stream* handle, vibra_spectrum_result* result) {
    if (handle == nullptr || result == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    if (result->struct_size != sizeof(vibra_spectrum_result)) {
        return VIBRA_C_BUFFER_SIZE_MISMATCH;
    }
    FrameSpectrum128 spectrum{};
    if (!handle->value.analyze_spectrum(spectrum)) {
        return VIBRA_C_NOT_READY;
    }
    vibra_spectrum_result replacement{};
    fill_spectrum_result(spectrum, replacement);
    *result = replacement;
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_timed_stream_get_clock(
    const vibra_c_timed_stream* handle, vibra_clock_state* result) {
    if (handle == nullptr || result == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    if (result->struct_size != sizeof(vibra_clock_state)) {
        return VIBRA_C_BUFFER_SIZE_MISMATCH;
    }
    const auto& source = handle->value.clock_state();
    vibra_clock_state replacement{};
    replacement.struct_size = sizeof replacement;
    replacement.counter_frequency = source.counter_frequency;
    replacement.baseline_counter_seconds = source.baseline_counter_seconds;
    replacement.measured_counter_seconds = source.measured_counter_seconds;
    replacement.offset_seconds = source.offset_seconds;
    replacement.previous_timestamp = source.previous_timestamp;
    replacement.elapsed_seconds = source.elapsed_seconds;
    *result = replacement;
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_frame_spectrum_analyze(
    const float* samples, ptrdiff_t rotation, vibra_spectrum_result* result) {
    if (samples == nullptr || result == nullptr) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    if (result->struct_size != sizeof(vibra_spectrum_result)) {
        return VIBRA_C_BUFFER_SIZE_MISMATCH;
    }
    FrameSpectrum128 spectrum{};
    if (!vibra::portable::analyze_frame_spectrum_128(samples, rotation,
                                                      spectrum)) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    vibra_spectrum_result replacement{};
    fill_spectrum_result(spectrum, replacement);
    *result = replacement;
    return VIBRA_C_OK;
}

uint32_t VIBRA_C_CALL vibra_c_native_export_count(void) {
    return kNativeExportCount;
}

const char* VIBRA_C_CALL vibra_c_native_export_symbol(uint32_t ordinal) {
    if (ordinal == 0u || ordinal > kNativeExportCount) {
        return nullptr;
    }
    return kNativeExports[ordinal - 1u];
}

uint32_t VIBRA_C_CALL vibra_c_native_export_status(uint32_t ordinal) {
    if (ordinal == 0u || ordinal > kNativeExportCount) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    return VIBRA_C_UNSUPPORTED;
}

uint32_t VIBRA_C_CALL vibra_c_native_export_resolve(
    uint32_t ordinal, void** function_out) {
    if (function_out != nullptr) {
        *function_out = nullptr;
    }
    if (function_out == nullptr || ordinal == 0u ||
        ordinal > kNativeExportCount) {
        return VIBRA_C_INVALID_ARGUMENT;
    }
    return VIBRA_C_UNSUPPORTED;
}
