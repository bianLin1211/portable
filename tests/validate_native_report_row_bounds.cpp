#include "vibra/native_report_row_bounds.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

struct Case {
    std::int32_t width;
    std::int32_t center;
    std::vector<std::int32_t> left;
    std::vector<std::int32_t> right;
    std::vector<std::int32_t> expected_left;
    std::vector<std::int32_t> expected_right;
    std::int32_t last;
    std::int32_t first_nonzero;
};

bool run(const Case& c) {
    const std::size_t rows = c.left.size();
    std::vector<std::int32_t> out_l(rows, 777);
    std::vector<std::int32_t> out_r(rows, 888);
    std::int32_t center = 999;
    vibra::portable::NativeReportRowLimits limits{-7, -9};
    if (!vibra::portable::native_report_row_bounds(
            c.left.data(), c.right.data(), rows, c.width, c.center,
            out_l.data(), out_r.data(), center, limits)) {
        return false;
    }
    return center == c.center && out_l == c.expected_left &&
           out_r == c.expected_right && limits.last_valid_row == c.last &&
           limits.first_nonzero_valid_row == c.first_nonzero;
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<Case> cases = {
        {64, 32, {10, 20, -1, 12, 13, 15}, {50, 60, 70, 80, 90, 100},
         {10, 20, -1, 12, 13, 15}, {50, 60, 70, 80, 90, 100}, 5, 1},
        {64, 32, {-1, 31, 30, 29, 31, 33}, {100, 64, 65, 66, 63, 95},
         {-1, -1, 30, 29, -1, -1}, {100, 64, 65, 66, 63, 95}, 3, 2},
        {64, 32, {10}, {50}, {10}, {50}, 0, 0},
        {64, 32, {-1}, {50}, {-1}, {50}, 0, 0},
        {64, 32, {1, 2, 3, 4}, {63, 62, 61, 60}, {1, 2, 3, 4}, {63, 62, 61, 60}, 3, 1},
        {95, 48, {0, 20, -7}, {95, 27, 80}, {0, 20, -7}, {95, -1, 80}, 0, 0},
        {32, 16, {1, 15, 10}, {31, 17, 25}, {1, 15, 10}, {31, 17, 25}, 2, 1},
        {320, 160, {100, 70, 50, 80}, {300, 200, 310, 290},
         {100, 70, 50, 80}, {300, 200, 310, 290}, 3, 1},
    };
    if (argc == 2 && std::string(argv[1]) == "--batch") {
        std::size_t rows, width;
        std::int64_t center;
        while (std::cin >> rows >> width >> center) {
            std::vector<std::int32_t> left(rows), right(rows);
            std::vector<std::int32_t> out_l(rows), out_r(rows);
            for (auto& x : left) std::cin >> x;
            for (auto& x : right) std::cin >> x;
            std::int32_t out_center = 0;
            vibra::portable::NativeReportRowLimits limits{};
            const bool ok = width <= 0x7fffffffU && center >= INT32_MIN &&
                            center <= INT32_MAX &&
                            vibra::portable::native_report_row_bounds(
                                left.data(), right.data(), rows,
                                static_cast<std::int32_t>(width),
                                static_cast<std::int32_t>(center), out_l.data(),
                                out_r.data(), out_center, limits);
            if (!ok || !std::cin) {
                std::cout << "ERR\n";
                return 1;
            }
            std::cout << "OK " << out_center << ' ' << limits.last_valid_row << ' '
                      << limits.first_nonzero_valid_row;
            for (auto x : out_l) std::cout << ' ' << x;
            for (auto x : out_r) std::cout << ' ' << x;
            std::cout << '\n';
        }
        return 0;
    }
    for (const auto& c : cases) {
        if (!run(c)) {
            std::cerr << "native report row bounds self-test failed\n";
            return 1;
        }
    }
    std::cout << "PASS native_report_row_bounds rows=" << cases.size() << '\n';
    return 0;
}
