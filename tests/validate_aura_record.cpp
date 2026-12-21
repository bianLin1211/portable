#include "vibra/aura_record.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using vibra::portable::AuraLine;
using vibra::portable::decode_native_aura_line;
using vibra::portable::kAuraNativeRecordBytes;

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_aura_record TESTDATA_DIR\n";
        return 2;
    }
    const std::string dir = argv[1];
    std::array<std::array<std::array<AuraLine, 480>, 2>, 3> expected{};
    std::array<std::array<int, 2>, 3> seen{};
    std::ifstream tsv(dir + "/native_aura_record_export_vectors.tsv");
    std::string line;
    while (std::getline(tsv, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream row(line);
        int n = -1, mode = -1, y = -1;
        AuraLine v{};
        if (!(row >> n >> mode >> y >> v.width_left >> v.width_right >>
              v.color_left >> v.color_right) ||
            n < 0 || n > 2 || mode < 0 || mode > 1 || y < 0 || y >= 480) {
            std::cerr << "invalid export fixture row\n";
            return 1;
        }
        expected[n][mode][y] = v;
        ++seen[n][mode];
    }
    if (!tsv.eof() || seen[0][0] == 0) {
        std::cerr << "incomplete export fixture\n";
        return 1;
    }

    std::size_t records_ok = 0;
    std::size_t comparisons = 0;
    std::size_t positive_widths = 0;
    for (int n = 0; n < 3; ++n) {
        for (int mode = 0; mode < 2; ++mode) {
            if (seen[n][mode] != 480) {
                std::cerr << "wrong row count for view " << n << '/' << mode << '\n';
                return 1;
            }
            const std::string path =
                dir + "/native_aura_records/aura_rows_n" + std::to_string(n) +
                "_m" + std::to_string(mode) + ".bin";
            std::ifstream file(path, std::ios::binary);
            std::string bytes((std::istreambuf_iterator<char>(file)),
                              std::istreambuf_iterator<char>());
            if (bytes.size() != 480 * kAuraNativeRecordBytes) {
                std::cerr << "wrong raw snapshot size: " << path << '\n';
                return 1;
            }
            for (std::size_t y = 0; y < 480; ++y) {
                // Deliberately copy to an odd byte address: the decoder must
                // not assume either alignment or an aligned host struct.
                std::array<std::uint8_t, kAuraNativeRecordBytes + 1> shifted{};
                std::memcpy(shifted.data() + 1,
                            bytes.data() + y * kAuraNativeRecordBytes,
                            kAuraNativeRecordBytes);
                AuraLine got{};
                if (!decode_native_aura_line(shifted.data() + 1,
                                             kAuraNativeRecordBytes, got)) {
                    std::cerr << "valid unaligned row rejected\n";
                    return 1;
                }
                const AuraLine& want = expected[n][mode][y];
                const bool exact = got.width_left == want.width_left &&
                    got.width_right == want.width_right &&
                    got.color_left == want.color_left &&
                    got.color_right == want.color_right;
                if (!exact) {
                    std::cerr << "native export mismatch at " << n << '/' << mode
                              << " row " << y << '\n';
                    return 1;
                }
                ++records_ok;
                comparisons += 4;
                positive_widths += (got.width_left > 0) + (got.width_right > 0);
            }
        }
    }

    AuraLine out{9, 8, 7, 6};
    if (decode_native_aura_line(nullptr, 104, out) ||
        out.width_left != 0 || out.width_right != 0 ||
        out.color_left != 0 || out.color_right != 0) {
        std::cerr << "null record contract failed\n";
        return 1;
    }
    out = AuraLine{9, 8, 7, 6};
    if (decode_native_aura_line(reinterpret_cast<const std::uint8_t*>("x"), 103, out) ||
        out.width_left != 0 || out.width_right != 0 ||
        out.color_left != 0 || out.color_right != 0) {
        std::cerr << "short record contract failed\n";
        return 1;
    }
    std::cout << "PASS native Aura record export: views=6 records=" << records_ok
              << " exported_fields=" << comparisons
              << " positive_width_fields=" << positive_widths
              << " unaligned_little_endian=true invalid_contract=true\n";
    return 0;
}
