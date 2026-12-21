#include "vibra/frame.hpp"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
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

// The native float image pool snapshots were read while the original engine
// was processing the supplied BGR24 frames. Compare IEEE-754 bits, not just
// mathematical equality: no scale, offset, gamma, or low-pass is permitted.
static int check_case(const char* label,
                      const std::vector<std::uint8_t>& input,
                      const std::vector<std::uint8_t>& native) {
    constexpr std::size_t kPixels = 640u * 480u;
    if (input.size() != kPixels * 3u || native.size() != kPixels * sizeof(float)) {
        return fail(std::string(label) + ": unexpected fixture length");
    }
    auto frame = Bgr24Frame::copy(input.data(), input.size(), 640, 480);
    if (!frame) return fail(std::string(label) + ": valid frame was rejected");
    const std::vector<float> actual = vibra::portable::mono_f32_from_bgr24(*frame);
    if (actual.size() != kPixels) return fail(std::string(label) + ": wrong pixel count");
    if (std::memcmp(actual.data(), native.data(), native.size()) != 0) {
        return fail(std::string(label) + ": float32 bits differ from native pool snapshot");
    }
    std::cout << "PASS luminance_f32 source=" << label << " pixels=" << kPixels
              << " exact_bits=true\n";
    return 0;
}

int main(int argc, char** argv) {
    if (argc != 5) {
        return fail("usage: validate_luminance gray.bgr gray.f32 color.bgr color.f32");
    }
    std::vector<std::uint8_t> grayInput, grayNative, colorInput, colorNative;
    if (!load(argv[1], grayInput) || !load(argv[2], grayNative) ||
        !load(argv[3], colorInput) || !load(argv[4], colorNative)) {
        return fail("cannot open native luminance oracle");
    }
    if (check_case("gray_f0", grayInput, grayNative) != 0 ||
        check_case("color_f1", colorInput, colorNative) != 0) {
        return 1;
    }

    const std::uint8_t pixels[] = {
        0, 0, 0,          // black
        80, 7, 20,        // max(7, floor(80 / 2)) = 40
        9, 17, 3,         // green dominates
        3, 7, 21,         // max(7, floor(21 / 2)) = 10
        0, 2, 1           // RB half rounds down to zero
    };
    auto tiny = Bgr24Frame::copy(pixels, sizeof(pixels), 5, 1);
    if (!tiny) return fail("tiny colour frame rejected");
    const auto values = vibra::portable::mono_f32_from_bgr24(*tiny);
    const float expected[] = {0.0f, 40.0f, 17.0f, 10.0f, 2.0f};
    if (values.size() != 5 ||
        std::memcmp(values.data(), expected, sizeof(expected)) != 0) {
        return fail("tiny colour widening differs");
    }
    std::cout << "PASS luminance_f32 ordered_colour_edges_and_unscaled_counts\n";
    return 0;
}
