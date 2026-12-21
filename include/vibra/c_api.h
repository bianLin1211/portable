#ifndef VIBRA_C_API_H
#define VIBRA_C_API_H

#include <stddef.h>
#include <stdint.h>

/*
 * Version 1 C ABI for the portable, already-migrated default stream.
 * This header is C11-compatible and also compiles as C++17.  The C ABI is
 * independent of the C++ class layout, is not a drop-in ViEngineExAPI.dll
 * replacement, and does not expose C++ types, exceptions, or ownership.
 */
#ifdef __cplusplus
extern "C" {
#endif

#ifndef VIBRA_C_ABI_VERSION
#define VIBRA_C_ABI_VERSION 1u
#endif
#ifndef VIBRA_C_ABI_VERSION_MAJOR
#define VIBRA_C_ABI_VERSION_MAJOR 1u
#endif
#ifndef VIBRA_C_ABI_VERSION_MINOR
#define VIBRA_C_ABI_VERSION_MINOR 0u
#endif

#if defined(_WIN32)
#define VIBRA_C_CALL __cdecl
#if defined(VIBRA_C_BUILD_DLL)
#define VIBRA_C_API __declspec(dllexport)
#elif defined(VIBRA_C_IMPORT_DLL)
#define VIBRA_C_API __declspec(dllimport)
#else
#define VIBRA_C_API
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define VIBRA_C_CALL
#define VIBRA_C_API __attribute__((visibility("default")))
#else
#define VIBRA_C_CALL
#define VIBRA_C_API
#endif

/* Status values are frozen unsigned 32-bit codes, never a C++ exception. */
#define VIBRA_C_OK UINT32_C(0)
#define VIBRA_C_INVALID_ARGUMENT UINT32_C(1)
#define VIBRA_C_INVALID_GEOMETRY UINT32_C(2)
#define VIBRA_C_INVALID_FRAME_SIZE UINT32_C(3)
#define VIBRA_C_REJECTED_TIMESTAMP UINT32_C(4)
#define VIBRA_C_NOT_READY UINT32_C(5)
#define VIBRA_C_BUFFER_SIZE_MISMATCH UINT32_C(6)
#define VIBRA_C_OUT_OF_MEMORY UINT32_C(7)
#define VIBRA_C_UNSUPPORTED UINT32_C(8)
#define VIBRA_C_INTERNAL_ERROR UINT32_C(9)

/* The first member of every versioned output is struct_size.  A caller
 * initializes it with sizeof(its type); a differing version is rejected
 * without writing output fields.  Inputs/outputs are caller-owned and
 * borrowed only for the call; successful calls never retain caller buffers.
 */
typedef struct vibra_stream_result {
    uint32_t struct_size;
    uint32_t reserved0;
    uint64_t frame_index;
    float sum_current;
    float sum_respond;
    float sum_alive;
    float sum_central;
    float sum_peripheral;
    uint32_t central_vectors;
    uint32_t peripheral_vectors;
    uint32_t respond_lanes;
    uint32_t evaluated_lanes;
    float f1x_ratio;
    float f1x_delta;
    float mean_current;
    float mean_respond;
    uint32_t has_period_publication;
    float period_f6;
    float period_f7;
    float period_f8;
    float period_f9;
    uint64_t f1x_history_releases;
} vibra_stream_result;

typedef struct vibra_spectrum_result {
    uint32_t struct_size;
    uint32_t reserved0;
    float normalized_magnitude[64];
    float f5x;
    float high_to_low_ratio;
    float histogram_normalized[256];
    int32_t histogram_permille[256];
} vibra_spectrum_result;

typedef struct vibra_clock_state {
    uint32_t struct_size;
    uint32_t reserved0;
    double counter_frequency;
    double baseline_counter_seconds;
    double measured_counter_seconds;
    double offset_seconds;
    double previous_timestamp;
    double elapsed_seconds;
} vibra_clock_state;

typedef struct vibra_c_default_stream vibra_c_default_stream;
typedef struct vibra_c_timed_stream vibra_c_timed_stream;

/* Return the C ABI contract number.  No library object is needed. */
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_abi_version(void);
VIBRA_C_API const char* VIBRA_C_CALL vibra_c_status_name(uint32_t status);

/* A null handle is invalid.  destroy(NULL) is a successful no-op.  A handle
 * is not internally synchronized: use one handle on one thread at a time.
 * Distinct handles, including clones, own independent mutable storage.
 */
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_default_stream_create(
    uint32_t width, uint32_t height, vibra_c_default_stream** out_handle);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_default_stream_clone(
    const vibra_c_default_stream* handle, vibra_c_default_stream** out_handle);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_default_stream_destroy(
    vibra_c_default_stream* handle);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_default_stream_reset(
    vibra_c_default_stream* handle);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_default_stream_frame_count(
    const vibra_c_default_stream* handle, uint64_t* out_frame_count);

/* bgr24_pixels borrows pixel_bytes tightly packed BGR24 bytes for this call.
 * pixel_bytes must equal width*height*3.  elapsed_seconds must be finite and
 * strictly greater than the previous accepted timestamp.  On success result
 * is replaced; on failure it is untouched.
 */
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_default_stream_push(
    vibra_c_default_stream* handle, const uint8_t* bgr24_pixels,
    size_t pixel_bytes, double elapsed_seconds, vibra_stream_result* result);

/* Writes normalized spectrum, tension and histogram on success.  Returns
 * VIBRA_C_NOT_READY before a post-bootstrap release; output is untouched on
 * every failure.  This call does not mutate the analyzer. */
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_default_stream_spectrum(
    const vibra_c_default_stream* handle, vibra_spectrum_result* result);

/* Timed analyzer with the observed default biquad taps.  The host supplies
 * raw counter ticks and frame timestamps; the API does not open a device or
 * schedule callbacks.  Invalid clock configuration is INVALID_ARGUMENT.
 */
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_create(
    uint32_t width, uint32_t height, double counter_frequency,
    double baseline_counter_seconds, vibra_c_timed_stream** out_handle);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_clone(
    const vibra_c_timed_stream* handle, vibra_c_timed_stream** out_handle);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_destroy(
    vibra_c_timed_stream* handle);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_start_engine(
    vibra_c_timed_stream* handle, int64_t startup_counter_ticks,
    double startup_timestamp);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_reset(
    vibra_c_timed_stream* handle);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_frame_count(
    const vibra_c_timed_stream* handle, uint64_t* out_frame_count);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_push(
    vibra_c_timed_stream* handle, const uint8_t* bgr24_pixels,
    size_t pixel_bytes, int64_t counter_ticks, double frame_timestamp,
    vibra_stream_result* result);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_spectrum(
    const vibra_c_timed_stream* handle, vibra_spectrum_result* result);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_timed_stream_get_clock(
    const vibra_c_timed_stream* handle, vibra_clock_state* result);

/* Standalone reconstruction of the 128-point spectrum kernel.  samples
 * borrows exactly 128 finite floats; rotation is signed.  result is replaced
 * only on success. */
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_frame_spectrum_analyze(
    const float* samples, ptrdiff_t rotation, vibra_spectrum_result* result);

/* Compatibility inventory for the 42 exports observed in the reference
 * Windows x64 ViEngineExAPI.dll.  Ordinals are one-based and symbols are
 * the original MSVC name-mangled spellings, never guessed C aliases.
 * Reference export status is always VIBRA_C_UNSUPPORTED: no original C++
 * class export is claimed callable through this ABI.  resolve always sets
 * function_out to NULL on failure.  All four calls are total and thread-safe.
 */
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_native_export_count(void);
VIBRA_C_API const char* VIBRA_C_CALL vibra_c_native_export_symbol(uint32_t ordinal);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_native_export_status(uint32_t ordinal);
VIBRA_C_API uint32_t VIBRA_C_CALL vibra_c_native_export_resolve(
    uint32_t ordinal, void** function_out);

#ifdef __cplusplus
}
#endif
#endif /* VIBRA_C_API_H */
