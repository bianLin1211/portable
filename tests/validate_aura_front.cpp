#include "vibra/aura_front.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using vibra::portable::AuraDefaultResult;
using vibra::portable::AuraPoint;

namespace {

int fail(const std::string& message) {
    std::cerr << "FAIL " << message << '\n';
    return 1;
}

bool load_bytes(const fs::path& path, std::vector<std::uint8_t>& bytes) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) return false;
    const std::streamoff size = input.tellg();
    if (size < 0) return false;
    bytes.resize(static_cast<std::size_t>(size));
    input.seekg(0);
    return bytes.empty() || static_cast<bool>(
        input.read(reinterpret_cast<char*>(bytes.data()), size));
}

bool load_i32(const fs::path& path, std::size_t count,
              std::vector<std::int32_t>& values) {
    std::vector<std::uint8_t> bytes;
    if (!load_bytes(path, bytes) || bytes.size() != count * sizeof(std::int32_t)) {
        return false;
    }
    values.resize(count);
    std::memcpy(values.data(), bytes.data(), bytes.size());
    return true;
}

bool load_u16(const fs::path& path, std::size_t count,
              std::vector<std::uint16_t>& values) {
    std::vector<std::uint8_t> bytes;
    if (!load_bytes(path, bytes) || bytes.size() != count * sizeof(std::uint16_t)) {
        return false;
    }
    values.resize(count);
    std::memcpy(values.data(), bytes.data(), bytes.size());
    return true;
}

template <std::size_t N>
bool same_ints(const std::array<std::int32_t, N>& got,
               const std::vector<std::int32_t>& expected) {
    return expected.size() == N &&
           std::memcmp(got.data(), expected.data(), N * sizeof(std::int32_t)) == 0;
}

template <std::size_t N>
bool same_points(const std::array<AuraPoint, N>& got,
                 const std::vector<std::int32_t>& expected) {
    if (expected.size() != 2 * N) return false;
    for (std::size_t i = 0; i < N; ++i) {
        if (got[i].x != expected[2 * i] || got[i].y != expected[2 * i + 1]) {
            return false;
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_aura_front testdata_directory");
    const fs::path root(argv[1]);
    std::ifstream manifest(root / "aura_front_manifest.tsv");
    if (!manifest) return fail("cannot open aura_front_manifest.tsv");

    constexpr std::size_t pixels =
        vibra::portable::kAuraDefaultWidth * vibra::portable::kAuraDefaultHeight;
    constexpr std::size_t rows = vibra::portable::kAuraGridHeight;

    std::size_t cases = 0;
    std::size_t total_grid_ones = 0;
    std::size_t total_curve_pixels = 0;
    std::string line;
    while (std::getline(manifest, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::string tag;
        int expected_c = 0, expected_c2 = 0;
        if (!(fields >> tag >> expected_c >> expected_c2)) {
            return fail("malformed manifest row");
        }
        std::vector<std::uint16_t> source;
        std::vector<std::int32_t> grid, extents, boundary, left, right;
        if (!load_u16(root / (tag + "source16.bin"), pixels, source) ||
            !load_i32(root / (tag + "grid.bin"), 48 * 60, grid) ||
            !load_i32(root / (tag + "extents.bin"), 96, extents) ||
            !load_i32(root / (tag + "boundary.bin"), 480 * 2, boundary) ||
            !load_i32(root / (tag + "curve0.bin"), 480 * 2, left) ||
            !load_i32(root / (tag + "curve1.bin"), 480 * 2, right)) {
            return fail(tag + ": cannot load complete native fixture set");
        }
        AuraDefaultResult result;
        if (!vibra::portable::build_aura_default_640x480(source.data(), result)) {
            return fail(tag + ": portable front end rejected valid source");
        }
        const bool same_grid = same_ints(result.grid, grid);
        const std::vector<std::int32_t> left_expected(extents.begin(), extents.begin() + 48);
        const std::vector<std::int32_t> right_expected(extents.begin() + 48, extents.end());
        const bool same_extents = same_ints(result.left_extent, left_expected) &&
                                  same_ints(result.right_extent, right_expected);
        const bool same_boundary = same_points(result.boundary, boundary);
        const bool same_left = same_points(result.left_curve, left);
        const bool same_right = same_points(result.right_curve, right);
        if (result.center_column != expected_c || result.center_position != expected_c2 ||
            !same_grid || !same_extents || !same_boundary || !same_left || !same_right) {
            std::cerr << "FAIL " << tag << ": center got=(" << result.center_column
                      << "," << result.center_position << ") native=(" << expected_c
                      << "," << expected_c2 << ")"
                      << " grid=" << same_grid << " extents=" << same_extents
                      << " boundary=" << same_boundary << " left=" << same_left
                      << " right=" << same_right << "\n";
            if (!same_grid) {
                int shown = 0;
                for (int y = 0; y < 48; ++y) {
                    for (int x = 0; x < 60; ++x) {
                        const int at = y * 60 + x;
                        if (result.grid[at] != grid[at] && shown++ < 20) {
                            std::cerr << "  grid[" << y << "," << x << "] got="
                                      << result.grid[at] << " native=" << grid[at] << "\n";
                        }
                    }
                }
                std::cerr << "  grid difference count=" << shown << "\n";
            }
            return 1;
        }
        for (std::int32_t value : result.grid) {
            if (value != 0) ++total_grid_ones;
        }
        for (int y = 0; y < 480; ++y) {
            if (result.left_curve[y].y != y || result.right_curve[y].y != y) {
                return fail(tag + ": curve row index mismatch");
            }
            total_curve_pixels += 2;
        }
        ++cases;
        std::cout << "PASS " << tag << " c=" << expected_c << " c2=" << expected_c2
                  << " boundary=480x2 grid=48x60 extents=2x48 curves=2x480 exact\n";
    }
    if (cases != 6) return fail("expected six captured native cases");

    AuraDefaultResult cleared;
    cleared.grid[0] = 123;
    if (vibra::portable::build_aura_default_640x480(nullptr, cleared) ||
        cleared.center_column != 0 || cleared.grid[0] != 0) {
        return fail("null source contract");
    }
    std::cout << "PASS summary: native_cases=" << cases
              << " boundary_rows=" << cases * 480
              << " final_grid_values=" << cases * 48 * 60
              << " nonzero_final_grid_values=" << total_grid_ones
              << " extents=" << cases * 2 * rows
              << " curve_points=" << total_curve_pixels
              << " all_exact=true null_contract=true\n";
    return 0;
}
