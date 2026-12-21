#include "vibra/frame.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

using vibra::portable::Bgr24Frame;

static int fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}

static bool load(const char* path, std::vector<std::uint8_t>& bytes) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    bytes.assign(std::istreambuf_iterator<char>(input),
                 std::istreambuf_iterator<char>());
    return input.good() || input.eof();
}

int main(int argc, char** argv) {
    if (argc != 7) {
        return fail("usage: validate_frame source.bgr native_source.bgr "
                    "gray_input.bgr native_gray.bgr color_input.bgr native_color.bgr");
    }
    std::vector<std::uint8_t> native;
    std::vector<std::uint8_t> input;
    if (!load(argv[1], native) || !load(argv[2], input)) {
        return fail("cannot open frame oracle");
    }
    if (native.size() != 640u * 480u * 3u || input.size() != native.size()) {
        return fail("unexpected frame dimensions or byte length");
    }
    if (native != input) return fail("native GetImgSrc differs from last supplied input");

    auto frame = Bgr24Frame::copy(input.data(), input.size(), 640, 480);
    if (!frame) return fail("valid BGR24 frame was rejected");
    if (frame->width() != 640 || frame->height() != 480 ||
        frame->byte_count() != native.size()) {
        return fail("frame metadata differs");
    }
    if (!std::equal(frame->data(), frame->data() + frame->byte_count(), native.begin())) {
        return fail("portable owned frame differs from native GetImgSrc");
    }

    // The frame owns its storage: mutating the caller's input must not alter it.
    input[0] ^= 0x5a;
    if (*frame->data() != native[0]) return fail("frame did not retain an owned copy");
    Bgr24Frame other = *frame;
    if (other.data() == frame->data()) return fail("copy unexpectedly aliases storage");
    if (!std::equal(other.data(), other.data() + other.byte_count(), native.begin())) {
        return fail("copy bytes differ");
    }

    if (Bgr24Frame::copy(native.data(), native.size(), 0, 480).has_value()) {
        return fail("zero width accepted");
    }
    if (Bgr24Frame::copy(native.data(), native.size(), 640, 0).has_value()) {
        return fail("zero height accepted");
    }
    if (Bgr24Frame::copy(native.data(), native.size() - 1, 640, 480).has_value()) {
        return fail("short input accepted");
    }
    if (Bgr24Frame::copy(native.data(), native.size() + 1, 640, 480).has_value()) {
        return fail("oversized input accepted");
    }
    if (Bgr24Frame::copy(nullptr, native.size(), 640, 480).has_value()) {
        return fail("null input accepted");
    }
    if (Bgr24Frame::copy(native.data(), native.size(),
                         std::numeric_limits<std::uint32_t>::max(),
                         std::numeric_limits<std::uint32_t>::max()).has_value()) {
        return fail("overflowing geometry accepted");
    }
    const std::uint8_t one[3] = {1, 2, 3};
    auto tiny = Bgr24Frame::copy(one, sizeof(one), 1, 1);
    if (!tiny || tiny->byte_count() != 3 || tiny->data()[0] != 1 ||
        tiny->data()[1] != 2 || tiny->data()[2] != 3) {
        return fail("minimal BGR frame was not retained");
    }

    std::cout << "PASS bgr24_source_frame bytes=" << native.size()
              << " width=640 height=480 matches_native_GetImgSrc\n";

    // SetCallbackOnImg8 baselines from two native sessions. The first input has
    // B == G == R in every pixel; the second is fully coloured/random.
    std::vector<std::uint8_t> gray_input;
    std::vector<std::uint8_t> native_gray;
    std::vector<std::uint8_t> color_input;
    std::vector<std::uint8_t> native_color;
    if (!load(argv[3], gray_input) || !load(argv[4], native_gray) ||
        !load(argv[5], color_input) || !load(argv[6], native_color)) {
        return fail("cannot open mono8 oracle");
    }
    auto gray_frame = Bgr24Frame::copy(gray_input.data(), gray_input.size(), 640, 480);
    auto color_frame = Bgr24Frame::copy(color_input.data(), color_input.size(), 640, 480);
    if (!gray_frame || !color_frame) return fail("oracle input rejected");
    const auto got_gray = mono8_from_bgr24(*gray_frame);
    const auto got_color = mono8_from_bgr24(*color_frame);
    if (gray_input.size() != 640u * 480u * 3u ||
        native_gray.size() != 640u * 480u ||
        native_color.size() != 640u * 480u) {
        return fail("mono8 oracle byte count differs");
    }
    for (std::size_t i = 0; i < native_gray.size(); ++i) {
        if (gray_input[i * 3] != gray_input[i * 3 + 1] ||
            gray_input[i * 3 + 1] != gray_input[i * 3 + 2] ||
            native_gray[i] != gray_input[i * 3 + 1]) {
            return fail("grayscale callback baseline is not identity on equal RGB channels");
        }
    }
    if (got_gray != native_gray) return fail("mono8 differs on grayscale native session");
    if (got_color != native_color) return fail("mono8 differs on coloured native session");
    if (got_color.size() != 640u * 480u) return fail("mono8 size differs");

    // Direct arithmetic boundary tests: floor on odd maximum, G wins only
    // when it is larger, and B/R share one maximum rule.
    struct Case { std::uint8_t b, g, r, expected; };
    const Case cases[] = {
        {0, 0, 0, 0}, {1, 0, 1, 0}, {2, 0, 1, 1}, {3, 5, 4, 5},
        {253, 0, 255, 127}, {41, 100, 200, 100}, {254, 127, 1, 127},
        {255, 128, 128, 128}, {7, 6, 13, 6}, {8, 6, 15, 7}
    };
    for (const auto& c : cases) {
        const std::uint8_t bgr[3] = {c.b, c.g, c.r};
        auto boundary_frame = Bgr24Frame::copy(bgr, sizeof(bgr), 1, 1);
        if (!boundary_frame) return fail("boundary BGR frame rejected");
        const auto mono = mono8_from_bgr24(*boundary_frame);
        if (mono.size() != 1 || mono[0] != c.expected) {
            return fail("mono8 arithmetic boundary differs");
        }
    }

    std::cout << "PASS mono8_from_bgr24 max(G,floor(max(B,R)/2)) "
              << "pixels=" << (gray_input.size() / 3) << " native_sessions=2 exact\n";

    // Native V10's 24-bit masked path (1803872b0) produces the same mono
    // value followed by a bytewise AND. The all-ones mask is checked directly
    // against both captured native outputs; additional masks exercise every
    // bit and varying positions against those same native mono baselines.
    const std::size_t pixels = native_gray.size();
    const std::array<const Bgr24Frame*, 2> frames = {&*gray_frame, &*color_frame};
    const std::array<const std::vector<std::uint8_t>*, 2> native_mono = {
        &native_gray, &native_color};
    std::vector<std::uint8_t> ones(pixels, 0xffu);
    std::size_t native_mask_bytes = 0;
    for (std::size_t session = 0; session < frames.size(); ++session) {
        const auto opaque = mono8_masked_from_bgr24(*frames[session], ones.data(), ones.size());
        if (!opaque || *opaque != *native_mono[session]) {
            return fail("all-ones masked mono differs from native callback output");
        }
        native_mask_bytes += pixels;
    }
    std::vector<std::uint8_t> mask(pixels);
    const std::uint8_t bit_masks[] = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80};
    for (std::size_t pattern = 0; pattern < 11; ++pattern) {
        for (std::size_t i = 0; i < pixels; ++i) {
            std::uint8_t m = 0;
            if (pattern < 8) {
                m = bit_masks[pattern];
            } else if (pattern == 8) {
                m = 0;
            } else if (pattern == 9) {
                m = static_cast<std::uint8_t>(i & 1u ? 0xa5u : 0x5au);
            } else {
                m = static_cast<std::uint8_t>((i * 73u + (i >> 8) * 151u + 19u) & 255u);
            }
            mask[i] = m;
        }
        for (std::size_t session = 0; session < frames.size(); ++session) {
            const auto got = mono8_masked_from_bgr24(*frames[session], mask.data(), mask.size());
            if (!got || got->size() != pixels) return fail("masked mono size differs");
            for (std::size_t i = 0; i < pixels; ++i) {
                if ((*got)[i] != static_cast<std::uint8_t>((*native_mono[session])[i] & mask[i])) {
                    return fail("masked mono bytewise AND differs");
                }
            }
        }
    }
    if (mono8_masked_from_bgr24(*gray_frame, nullptr, pixels).has_value() ||
        mono8_masked_from_bgr24(*gray_frame, mask.data(), pixels - 1).has_value() ||
        mono8_masked_from_bgr24(*gray_frame, mask.data(), pixels + 1).has_value()) {
        return fail("invalid mask pointer or size accepted");
    }
    const std::uint8_t tiny_mask = 0xf6u;
    const auto tiny_masked = mono8_masked_from_bgr24(*tiny, &tiny_mask, 1);
    if (!tiny_masked || tiny_masked->size() != 1 ||
        (*tiny_masked)[0] != static_cast<std::uint8_t>(tiny->data()[1] & tiny_mask)) {
        return fail("single-byte mask failed");
    }
    std::cout << "PASS mono8_masked_from_bgr24 native_all_ones_bytes=" << native_mask_bytes
              << " bit_patterns=11 sessions=2 checked_mask_bytes=" << (pixels * 11 * 2)
              << " invalid_mask_contracts=3/3 single_byte_mask=true exact\n";
    return 0;
}
