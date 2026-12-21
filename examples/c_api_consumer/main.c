#include "vibra/c_api.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            fprintf(stderr, "C_API_CONSUMER_FAIL line=%d check=%s\n",       \
                    __LINE__, #condition);                                   \
            return 1;                                                        \
        }                                                                    \
    } while (0)

static void make_frame(uint8_t* pixels, unsigned frame)
{
    unsigned x;
    unsigned y;
    unsigned c;
    for (y = 0u; y < 5u; ++y) {
        for (x = 0u; x < 16u; ++x) {
            uint32_t value = (uint32_t)(frame + 1u) * UINT32_C(2654435761) +
                             (uint32_t)(y * 16u + x + 1u) *
                                 UINT32_C(2246822519);
            for (c = 0u; c < 3u; ++c) {
                value = value * UINT32_C(1664525) + UINT32_C(1013904223);
                pixels[(y * 16u + x) * 3u + c] = (uint8_t)(value >> 24);
            }
        }
    }
}

int main(void)
{
    enum { width = 16, height = 5, bytes = width * height * 3 };
    uint8_t pixels[bytes];
    vibra_c_default_stream* stream = NULL;
    vibra_c_default_stream* clone = NULL;
    vibra_stream_result result;
    vibra_stream_result before;
    vibra_spectrum_result spectrum;
    uint64_t count = 0u;
    uint64_t releases = 0u;
    uint32_t status;
    unsigned frame;
    void* function = NULL;

    CHECK(vibra_c_abi_version() == VIBRA_C_ABI_VERSION);
    CHECK(strcmp(vibra_c_status_name(VIBRA_C_OK), "ok") == 0);
    CHECK(strcmp(vibra_c_status_name(UINT32_C(999)), "unknown") == 0);
    CHECK(vibra_c_native_export_count() == 42u);
    CHECK(vibra_c_native_export_symbol(1u) != NULL);
    CHECK(vibra_c_native_export_symbol(0u) == NULL);
    CHECK(vibra_c_native_export_status(42u) == VIBRA_C_UNSUPPORTED);
    CHECK(vibra_c_native_export_resolve(1u, &function) ==
              VIBRA_C_UNSUPPORTED &&
          function == NULL);

    status = vibra_c_default_stream_create(7u, height, &stream);
    CHECK(status == VIBRA_C_INVALID_GEOMETRY && stream == NULL);
    CHECK(vibra_c_default_stream_create(width, height, &stream) ==
          VIBRA_C_OK);
    CHECK(stream != NULL);
    memset(&spectrum, 0, sizeof spectrum);
    spectrum.struct_size = (uint32_t)sizeof spectrum;
    spectrum.normalized_magnitude[0] = 123.0f;
    CHECK(vibra_c_default_stream_spectrum(stream, &spectrum) ==
              VIBRA_C_NOT_READY &&
          spectrum.normalized_magnitude[0] == 123.0f);

    memset(&result, 0, sizeof result);
    result.struct_size = (uint32_t)sizeof result;
    for (frame = 0u; frame < 24u; ++frame) {
        make_frame(pixels, frame);
        status = vibra_c_default_stream_push(
            stream, pixels, sizeof pixels, (double)(frame + 1u) * 0.04,
            &result);
        CHECK(status == VIBRA_C_OK);
        CHECK(result.frame_index == (uint64_t)frame);
        CHECK(result.struct_size == sizeof result);
        releases = result.f1x_history_releases;
    }
    CHECK(vibra_c_default_stream_frame_count(stream, &count) == VIBRA_C_OK &&
          count == 24u);
    CHECK(releases == 23u);
    status = vibra_c_default_stream_spectrum(stream, &spectrum);
    CHECK(status == VIBRA_C_OK && spectrum.normalized_magnitude[0] == 0.0f);
    CHECK(spectrum.f5x >= 0.0f && spectrum.high_to_low_ratio >= 0.0f);

    CHECK(vibra_c_default_stream_clone(stream, &clone) == VIBRA_C_OK &&
          clone != NULL);
    make_frame(pixels, 24u);
    CHECK(vibra_c_default_stream_push(clone, pixels, sizeof pixels, 1.04,
                                      &result) == VIBRA_C_OK);
    CHECK(vibra_c_default_stream_frame_count(clone, &count) == VIBRA_C_OK &&
          count == 25u);
    CHECK(vibra_c_default_stream_frame_count(stream, &count) == VIBRA_C_OK &&
          count == 24u);

    CHECK(vibra_c_default_stream_reset(stream) == VIBRA_C_OK);
    CHECK(vibra_c_default_stream_frame_count(stream, &count) == VIBRA_C_OK &&
          count == 0u);
    make_frame(pixels, 0u);
    CHECK(vibra_c_default_stream_push(stream, pixels, sizeof pixels, 0.04,
                                      &result) == VIBRA_C_OK);
    before = result;
    CHECK(vibra_c_default_stream_push(stream, pixels, sizeof pixels, 0.04,
                                      &result) ==
          VIBRA_C_REJECTED_TIMESTAMP);
    CHECK(memcmp(&before, &result, sizeof result) == 0);
    CHECK(vibra_c_default_stream_push(stream, pixels, sizeof pixels - 1u,
                                      0.08, &result) ==
          VIBRA_C_INVALID_FRAME_SIZE);
    CHECK(memcmp(&before, &result, sizeof result) == 0);
    CHECK(vibra_c_default_stream_frame_count(NULL, &count) ==
          VIBRA_C_INVALID_ARGUMENT);
    CHECK(vibra_c_default_stream_destroy(clone) == VIBRA_C_OK);
    CHECK(vibra_c_default_stream_destroy(stream) == VIBRA_C_OK);
    CHECK(vibra_c_default_stream_destroy(NULL) == VIBRA_C_OK);
    puts("C_API_CONSUMER_OK version=1 frames=24 releases=23 "
         "spectrum_ready=1 reset_reuse=1 clone_independent=1");
    return 0;
}
