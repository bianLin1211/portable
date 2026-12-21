#include "vibra/native_contour_bounds.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

bool check_rect(std::int32_t width, std::int32_t height) {
    std::vector<std::int32_t> left(static_cast<std::size_t>(height) * 2, 777);
    std::vector<std::int32_t> right(left.size(), 888);
    std::int32_t center = 999;
    if (!vibra::portable::generate_native_contour_mode0_rect(
            width, height, left.data(), right.data(), center) ||
        center != width / 2) {
        return false;
    }
    for (std::int32_t row = 0; row < height; ++row) {
        if (left[2 * row] != 1 || right[2 * row] != width - 1 ||
            left[2 * row + 1] != row || right[2 * row + 1] != row) {
            return false;
        }
    }
    return true;
}

bool check_arcs(std::int32_t width, std::int32_t height) {
    std::vector<std::int32_t> left(static_cast<std::size_t>(height) * 2, 777);
    std::vector<std::int32_t> right(left.size(), 888);
    std::int32_t center = 999;
    if (!vibra::portable::generate_native_contour_mode5_arcs(
            width, height, left.data(), right.data(), center) ||
        center != width / 2) {
        return false;
    }
    for (std::int32_t row = 0; row < height; ++row) {
        const std::int32_t l = left[2 * row];
        const std::int32_t r = right[2 * row];
        if (left[2 * row + 1] != row || right[2 * row + 1] != row ||
            l > center || r < center || (l + r) != 2 * center) {
            return false;
        }
    }
    return true;
}

bool check_vertical(std::int32_t width, std::int32_t height) {
    std::vector<std::int32_t> pairs(static_cast<std::size_t>(height) * 2, 777);
    if (!vibra::portable::generate_native_vertical_pairs(
            width, height, pairs.data())) {
        return false;
    }
    const bool rectangle = width < 64 || height < 64;
    for (std::int32_t row = 0; row < height; ++row) {
        if (rectangle && (pairs[2 * row] != 1 ||
                          pairs[2 * row + 1] != width - 1)) {
            return false;
        }
        if (!rectangle &&
            pairs[2 * row + 1] != width - pairs[2 * row] - 1) return false;
    }
    if (width == 64 && height == 64) {
        if (pairs[0] != -10 || pairs[1] != 73) return false;
        for (std::int32_t row = 41; row < 64; ++row) {
            if (pairs[2 * row] != pairs[2 * (80 - row)]) return false;
        }
    }
    return true;
}

bool check_mode3(std::int32_t width, std::int32_t height,
                 const std::vector<std::int16_t>& mask,
                 const std::vector<std::int32_t>& expected_left,
                 const std::vector<std::int32_t>& expected_right,
                 std::int32_t expected_center) {
    const std::size_t pair_count = static_cast<std::size_t>(height) * 2;
    std::vector<std::int32_t> left(pair_count, 777);
    std::vector<std::int32_t> right(pair_count, 888);
    std::int32_t center = -123;
    if (!vibra::portable::generate_native_contour_mode3_mask(
            width, height, mask.data(), left.data(), right.data(), center)) {
        return false;
    }
    return center == expected_center && left == expected_left &&
           right == expected_right;
}

bool check_tracked(std::int32_t width, std::int32_t height,
                   std::int32_t mode, std::int32_t slot,
                   const std::array<std::uint8_t, 11>& active,
                   const std::array<vibra::portable::NativeContourTrackedRect, 11>& rects,
                   const std::vector<std::int32_t>& expected_left,
                   const std::vector<std::int32_t>& expected_right,
                   std::int32_t expected_center) {
    std::vector<std::int32_t> left(static_cast<std::size_t>(height) * 2, 777);
    std::vector<std::int32_t> right(left.size(), 888);
    std::int32_t center = -123;
    if (!vibra::portable::generate_native_contour_tracked_rect(
            width, height, mode, slot, active.data(), rects.data(), left.data(),
            right.data(), center)) {
        return false;
    }
    return center == expected_center && left == expected_left &&
           right == expected_right;
}

std::vector<std::int32_t> tracked_pairs(const std::vector<std::int32_t>& values) {
    std::vector<std::int32_t> pairs;
    for (std::size_t row = 0; row < values.size(); ++row) {
        pairs.push_back(values[row]);
        pairs.push_back(static_cast<std::int32_t>(row));
    }
    return pairs;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--batch") {
        std::int64_t mode, width, height;
        while (std::cin >> mode >> width >> height) {
            if (width < 1 || height < 1 || width > INT32_MAX ||
                height > INT32_MAX || (mode != 0 && mode != 5)) {
                std::cout << "ERR\n";
                return 1;
            }
            std::vector<std::int32_t> left(static_cast<std::size_t>(height) * 2);
            std::vector<std::int32_t> right(left.size());
            std::int32_t center = 0;
            const auto w = static_cast<std::int32_t>(width);
            const auto h = static_cast<std::int32_t>(height);
            const bool ok = mode == 0
                ? vibra::portable::generate_native_contour_mode0_rect(
                      w, h, left.data(), right.data(), center)
                : vibra::portable::generate_native_contour_mode5_arcs(
                      w, h, left.data(), right.data(), center);
            if (!ok) {
                std::cout << "ERR\n";
                return 1;
            }
            std::cout << "OK " << center;
            for (auto value : left) std::cout << ' ' << value;
            for (auto value : right) std::cout << ' ' << value;
            std::cout << '\n';
        }
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--batch-vertical") {
        std::int64_t width, height;
        while (std::cin >> width >> height) {
            if (width < 1 || height < 1 || width > INT32_MAX ||
                height > INT32_MAX) {
                std::cout << "ERR\n";
                return 1;
            }
            std::vector<std::int32_t> pairs(static_cast<std::size_t>(height) * 2);
            if (!vibra::portable::generate_native_vertical_pairs(
                    static_cast<std::int32_t>(width),
                    static_cast<std::int32_t>(height), pairs.data())) {
                std::cout << "ERR\n";
                return 1;
            }
            std::cout << "OK";
            for (auto value : pairs) std::cout << ' ' << value;
            std::cout << '\n';
        }
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--batch-small") {
        std::int64_t width, height;
        while (std::cin >> width >> height) {
            if (width < 1 || height < 1 || width > 64 || height > 64) {
                std::cout << "ERR\n";
                return 1;
            }
            std::vector<std::int32_t> left(static_cast<std::size_t>(height) * 2);
            std::vector<std::int32_t> right(static_cast<std::size_t>(height) * 2);
            std::int32_t center = -1;
            if (!vibra::portable::generate_native_contour_mode0_small(
                    static_cast<std::int32_t>(width),
                    static_cast<std::int32_t>(height), left.data(), right.data(),
                    center)) {
                std::cout << "ERR\n";
                return 1;
            }
            std::cout << "OK " << center;
            for (auto value : left) std::cout << ' ' << value;
            for (auto value : right) std::cout << ' ' << value;
            std::cout << '\n';
        }
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--batch-mode3") {
        std::int64_t width, height;
        while (std::cin >> width >> height) {
            if (width < 1 || height < 1 || width > INT32_MAX ||
                height > INT32_MAX) {
                std::cout << "ERR\n";
                return 1;
            }
            const auto w = static_cast<std::int32_t>(width);
            const auto h = static_cast<std::int32_t>(height);
            std::vector<std::int16_t> mask(
                static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
            std::int64_t sample;
            for (auto& value : mask) {
                if (!(std::cin >> sample) || sample < INT16_MIN || sample > INT16_MAX) {
                    std::cout << "ERR\n";
                    return 1;
                }
                value = static_cast<std::int16_t>(sample);
            }
            std::vector<std::int32_t> left(static_cast<std::size_t>(height) * 2);
            std::vector<std::int32_t> right(left.size());
            std::int32_t center = 0;
            if (!vibra::portable::generate_native_contour_mode3_mask(
                    w, h, mask.data(), left.data(), right.data(), center)) {
                std::cout << "ERR\n";
                return 1;
            }
            std::cout << "OK " << center;
            for (auto value : left) std::cout << ' ' << value;
            for (auto value : right) std::cout << ' ' << value;
            std::cout << '\n';
        }
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--batch-tracked") {
        std::int64_t width, height, mode, slot;
        while (std::cin >> width >> height >> mode >> slot) {
            if (width < 1 || height < 1 || width > INT32_MAX ||
                height > INT32_MAX || mode < INT32_MIN || mode > INT32_MAX ||
                slot < INT32_MIN || slot > INT32_MAX) {
                std::cout << "ERR\n";
                return 1;
            }
            std::array<std::uint8_t, 11> active{};
            std::array<vibra::portable::NativeContourTrackedRect, 11> rects{};
            for (auto& flag : active) {
                std::int64_t value;
                if (!(std::cin >> value) || value < 0 || value > 255) {
                    std::cout << "ERR\n";
                    return 1;
                }
                flag = static_cast<std::uint8_t>(value);
            }
            for (auto& rect : rects) {
                std::int64_t x0, y0, x1, y1;
                if (!(std::cin >> x0 >> y0 >> x1 >> y1) ||
                    x0 < INT32_MIN || x0 > INT32_MAX ||
                    y0 < INT32_MIN || y0 > INT32_MAX ||
                    x1 < INT32_MIN || x1 > INT32_MAX ||
                    y1 < INT32_MIN || y1 > INT32_MAX) {
                    std::cout << "ERR\n";
                    return 1;
                }
                rect = {static_cast<std::int32_t>(x0), static_cast<std::int32_t>(y0),
                        static_cast<std::int32_t>(x1), static_cast<std::int32_t>(y1)};
            }
            const auto w = static_cast<std::int32_t>(width);
            const auto h = static_cast<std::int32_t>(height);
            std::vector<std::int32_t> left(static_cast<std::size_t>(height) * 2);
            std::vector<std::int32_t> right(left.size());
            std::int32_t center = 0;
            if (!vibra::portable::generate_native_contour_tracked_rect(
                    w, h, static_cast<std::int32_t>(mode),
                    static_cast<std::int32_t>(slot), active.data(), rects.data(),
                    left.data(), right.data(), center)) {
                std::cout << "ERR\n";
                return 1;
            }
            std::cout << "OK " << center;
            for (auto value : left) std::cout << ' ' << value;
            for (auto value : right) std::cout << ' ' << value;
            std::cout << '\n';
        }
        return 0;
    }
    std::size_t checks = 0;
    for (std::int32_t width : {1, 2, 7, 32, 63, 64}) {
        for (std::int32_t height : {1, 2, 9, 64}) {
            if (width == 64 && height == 64) continue;
            if (!check_rect(width, height)) {
                std::cerr << "contour mode0 rectangle self-test failed\n";
                return 1;
            }
            ++checks;
        }
    }
    for (auto [width, height] : {std::pair{1, 1}, {2, 2}, {33, 65}, {64, 64},
                                 {95, 48}, {95, 95}, {640, 480}, {7680, 16}}) {
        if (!check_arcs(width, height)) {
            std::cerr << "contour mode5 arc self-test failed\n";
            return 1;
        }
        ++checks;
    }
    std::vector<std::int32_t> left(960), right(960);
    std::int32_t center = 0;
    if (!vibra::portable::generate_native_contour_mode5_arcs(
            640, 480, left.data(), right.data(), center) ||
        left[0] != 320 || right[0] != 320 || left[2 * 240] != 128 ||
        right[2 * 240] != 512) {
        std::cerr << "contour fixed vector failed\n";
        return 1;
    }
    ++checks;
    std::vector<std::int32_t> tiny_left(128), tiny_right(128);
    if (vibra::portable::generate_native_contour_mode0_rect(
            64, 64, tiny_left.data(), tiny_right.data(), center)) {
        std::cerr << "64x64 must not use rectangle branch\n";
        return 1;
    }
    ++checks;
    for (auto [width, height] : {std::pair{1, 1}, {63, 64}, {64, 63},
                                 {64, 64}, {65, 64}, {128, 128}, {640, 480},
                                 {1920, 1080}, {4097, 65}}) {
        if (!check_vertical(width, height)) {
            std::cerr << "vertical bounds self-test failed at " << width << 'x'
                      << height << '\n';
            return 1;
        }
        ++checks;
    }
    std::vector<std::int32_t> small_left(128), small_right(128);
    if (!vibra::portable::generate_native_contour_mode0_small(
            64, 64, small_left.data(), small_right.data(), center) ||
        center != 32 || small_left[0] != -10 || small_left[1] != 0 ||
        small_right[0] != 73 || small_right[1] != 0) {
        std::cerr << "mode0 small nonlinear self-test failed\n";
        return 1;
    }
    ++checks;
    {
        std::vector<std::int16_t> mask(30, 0);
        mask[10 + 2] = -32768;
        mask[20 + 3] = 32767;
        mask[20 + 6] = -1;
        if (!check_mode3(10, 3, mask,
                         {5, 0, 5, 1, 0, 2}, {5, 0, 5, 1, 9, 2}, 5)) {
            std::cerr << "mode3 signed-mask self-test failed\n";
            return 1;
        }
        ++checks;
    }
    {
        std::vector<std::int16_t> mask(12, 0);
        mask[2] = 1;
        if (!check_mode3(12, 1, mask, {6, 0}, {6, 0}, 6)) {
            std::cerr << "mode3 low-right collapse self-test failed\n";
            return 1;
        }
        ++checks;
    }
    {
        std::vector<std::int16_t> mask(5, 0);
        mask[2] = 1;
        if (!check_mode3(5, 1, mask, {2, 0}, {5, 0}, 2)) {
            std::cerr << "mode3 right-overwidth self-test failed\n";
            return 1;
        }
        ++checks;
    }
    for (std::int32_t width : {1, 2, 3, 4}) {
        std::vector<std::int16_t> mask(static_cast<std::size_t>(width), 1);
        const std::int32_t c = width / 2;
        if (!check_mode3(width, 1, mask, {c, 0}, {c, 0}, c)) {
            std::cerr << "mode3 short-row self-test failed\n";
            return 1;
        }
        ++checks;
    }
    {
        std::array<std::uint8_t, 11> active{};
        std::array<vibra::portable::NativeContourTrackedRect, 11> rects{};
        const std::vector<std::int32_t> fallback =
            tracked_pairs(std::vector<std::int32_t>(3, 63));
        if (!check_tracked(127, 3, 2, 0, active, rects, fallback, fallback, 63)) {
            std::cerr << "tracked empty-snapshot fallback failed\n";
            return 1;
        }
        ++checks;
    }
    {
        std::array<std::uint8_t, 11> active{};
        std::array<vibra::portable::NativeContourTrackedRect, 11> rects{};
        active[0] = 255;
        rects[0] = {10, 2, 26, 12};
        const std::vector<std::int32_t> left_values{
            14, 13, 12, 11, 11, 10, 10, 10, 10, 10, 11, 11, 12, 13, 14, 18};
        const std::vector<std::int32_t> right_values{
            22, 23, 24, 25, 25, 26, 26, 26, 26, 26, 25, 25, 24, 23, 22, 18};
        if (!check_tracked(40, 16, 2, 0, active, rects,
                           tracked_pairs(left_values), tracked_pairs(right_values),
                           18)) {
            std::cerr << "tracked rounded ellipse failed\n";
            return 1;
        }
        ++checks;
        if (!check_tracked(127, 4, 2, 3, active, rects,
                           tracked_pairs(std::vector<std::int32_t>(4, 63)),
                           tracked_pairs(std::vector<std::int32_t>(4, 63)), 63)) {
            std::cerr << "tracked mode2 nonzero-slot fallback failed\n";
            return 1;
        }
        ++checks;
        if (!check_tracked(127, 4, 4, 1, active, rects,
                           tracked_pairs(std::vector<std::int32_t>(4, 0)),
                           tracked_pairs(std::vector<std::int32_t>(4, 0)), 0)) {
            std::cerr << "tracked inactive mode4 slot did not yield zero center\n";
            return 1;
        }
        ++checks;
    }
    {
        std::array<std::uint8_t, 11> active{};
        std::array<vibra::portable::NativeContourTrackedRect, 11> rects{};
        active[0] = 7;
        rects[0] = {200, 0, 400, 80};
        const std::vector<std::int32_t> left_values{208, 208, 208};
        const std::vector<std::int32_t> right_values{15, 15, 15};
        if (!check_tracked(16, 3, 4, 0, active, rects,
                           tracked_pairs(left_values), tracked_pairs(right_values),
                           300)) {
            std::cerr << "tracked asymmetric right clamp failed\n";
            return 1;
        }
        ++checks;
        rects[0] = {0, 0, 20, 10};
        active[3] = 2;
        rects[3] = {40, 20, 80, 40};
        if (!check_tracked(100, 1, 2, 0, active, rects,
                           tracked_pairs(std::vector<std::int32_t>(1, 60)),
                           tracked_pairs(std::vector<std::int32_t>(1, 60)), 60)) {
            std::cerr << "tracked largest-area selection failed\n";
            return 1;
        }
        ++checks;
        rects[3] = {40, 20, 60, 30};
        if (!check_tracked(100, 1, 2, 0, active, rects,
                           tracked_pairs(std::vector<std::int32_t>(1, 1)),
                           tracked_pairs(std::vector<std::int32_t>(1, 19)), 10)) {
            std::cerr << "tracked positive-area tie did not keep first slot\n";
            return 1;
        }
        ++checks;
    }
    {
        std::array<std::uint8_t, 11> active{};
        std::array<vibra::portable::NativeContourTrackedRect, 11> rects{};
        active[0] = 1;
        active[1] = 3;
        rects[0] = {40, 0, 20, 10};
        rects[1] = {100, 0, 80, 10};
        if (!check_tracked(128, 1, 2, 0, active, rects,
                           tracked_pairs(std::vector<std::int32_t>(1, 90)),
                           tracked_pairs(std::vector<std::int32_t>(1, 90)), 90)) {
            std::cerr << "tracked negative-area replacement failed\n";
            return 1;
        }
        ++checks;
    }
    std::cout << "PASS native_contour_bounds checks=" << checks << '\n';
    return 0;
}
