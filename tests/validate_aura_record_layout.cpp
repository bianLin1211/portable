#include "vibra/aura_record.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using vibra::portable::AuraLine;
using vibra::portable::AuraNativeRowScalars;
using vibra::portable::decode_native_aura_line;
using vibra::portable::decode_native_aura_row_scalars;
using vibra::portable::kAuraNativeRecordBytes;

namespace {

std::uint32_t float_bits(float v) {
    std::uint32_t u = 0;
    std::memcpy(&u, &v, sizeof u);
    return u;
}

float from_bits(std::uint32_t u) {
    float v = 0.0f;
    std::memcpy(&v, &u, sizeof v);
    return v;
}

AuraNativeRowScalars sentinel() {
    AuraNativeRowScalars v{};
    v.int00_to_28.fill(-1234567);
    v.float48 = -17.25f;
    v.float52 = 18.5f;
    v.int56_to_68 = {-3, -4, -5, -6};
    v.color_left = -7;
    v.color_right = -8;
    v.float80 = -19.75f;
    v.float84 = 20.25f;
    v.int88_and_92 = {-9, -10};
    v.width_left = -11;
    v.width_right = -12;
    return v;
}

bool is_cleared(const AuraNativeRowScalars& v) {
    for (int x : v.int00_to_28) if (x != 0) return false;
    if (float_bits(v.float48) != 0 || float_bits(v.float52) != 0) return false;
    for (int x : v.int56_to_68) if (x != 0) return false;
    if (v.color_left != 0 || v.color_right != 0) return false;
    if (float_bits(v.float80) != 0 || float_bits(v.float84) != 0) return false;
    for (int x : v.int88_and_92) if (x != 0) return false;
    return v.width_left == 0 && v.width_right == 0;
}

bool same_bits(const AuraNativeRowScalars& a, const AuraNativeRowScalars& b) {
    for (std::size_t i = 0; i < a.int00_to_28.size(); ++i)
        if (a.int00_to_28[i] != b.int00_to_28[i]) return false;
    if (float_bits(a.float48) != float_bits(b.float48) ||
        float_bits(a.float52) != float_bits(b.float52)) return false;
    for (std::size_t i = 0; i < a.int56_to_68.size(); ++i)
        if (a.int56_to_68[i] != b.int56_to_68[i]) return false;
    if (a.color_left != b.color_left || a.color_right != b.color_right) return false;
    if (float_bits(a.float80) != float_bits(b.float80) ||
        float_bits(a.float84) != float_bits(b.float84)) return false;
    for (std::size_t i = 0; i < a.int88_and_92.size(); ++i)
        if (a.int88_and_92[i] != b.int88_and_92[i]) return false;
    return a.width_left == b.width_left && a.width_right == b.width_right;
}

bool fields_equal(const AuraNativeRowScalars& got, const AuraNativeRowScalars& want) {
    return got.int00_to_28 == want.int00_to_28 &&
        float_bits(got.float48) == float_bits(want.float48) &&
        float_bits(got.float52) == float_bits(want.float52) &&
        got.int56_to_68 == want.int56_to_68 &&
        got.color_left == want.color_left && got.color_right == want.color_right &&
        float_bits(got.float80) == float_bits(want.float80) &&
        float_bits(got.float84) == float_bits(want.float84) &&
        got.int88_and_92 == want.int88_and_92 &&
        got.width_left == want.width_left && got.width_right == want.width_right;
}

std::uint32_t parse_bits(const std::string& text) {
    if (text.size() != 8) throw std::runtime_error("expected 8 hex digits");
    for (char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')))
            throw std::runtime_error("expected uppercase hex bits");
    }
    return static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_aura_record_layout TESTDATA_DIR\n";
        return 2;
    }
    try {
        const std::string dir = argv[1];
        std::array<std::array<std::array<AuraNativeRowScalars, 480>, 2>, 3> expected{};
        std::array<std::array<std::array<bool, 480>, 2>, 3> seen{};
        std::array<std::array<int, 2>, 3> counts{};
        std::ifstream tsv(dir + "/native_aura_row_scalar_vectors.tsv");
        std::string line;
        std::size_t tsv_rows = 0;
        while (std::getline(tsv, line)) {
            if (line.empty() || line[0] == '#' || line.rfind("view\trow\t", 0) == 0) continue;
            std::istringstream row(line);
            std::string view;
            int y = -1;
            if (!(row >> view >> y) || view.size() != 5 || view[0] != 'n' ||
                view[2] != '_' || view[3] != 'm') {
                std::cerr << "invalid scalar fixture key\n";
                return 1;
            }
            const int n = view[1] - '0';
            const int mode = view[4] - '0';
            if (n < 0 || n > 2 || mode < 0 || mode > 1 || y < 0 || y >= 480 ||
                seen[n][mode][y]) {
                std::cerr << "invalid or duplicate scalar fixture row\n";
                return 1;
            }
            AuraNativeRowScalars v{};
            std::uint32_t f48 = 0, f52 = 0, f80 = 0, f84 = 0;
            bool ok = true;
            for (std::size_t i = 0; i < v.int00_to_28.size(); ++i)
                ok = ok && (row >> v.int00_to_28[i]);
            std::string a, b, c, d;
            ok = ok && (row >> a >> b);
            if (ok) {
                f48 = parse_bits(a);
                f52 = parse_bits(b);
                v.float48 = from_bits(f48);
                v.float52 = from_bits(f52);
            }
            for (std::size_t i = 0; i < v.int56_to_68.size(); ++i)
                ok = ok && (row >> v.int56_to_68[i]);
            ok = ok && (row >> v.color_left >> v.color_right >> c >> d);
            if (ok) {
                f80 = parse_bits(c);
                f84 = parse_bits(d);
                v.float80 = from_bits(f80);
                v.float84 = from_bits(f84);
            }
            for (std::size_t i = 0; i < v.int88_and_92.size(); ++i)
                ok = ok && (row >> v.int88_and_92[i]);
            ok = ok && (row >> v.width_left >> v.width_right);
            std::string extra;
            if (!ok || (row >> extra)) {
                std::cerr << "wrong scalar fixture width\n";
                return 1;
            }
            expected[n][mode][y] = v;
            seen[n][mode][y] = true;
            ++counts[n][mode];
            ++tsv_rows;
        }
        if (!tsv.eof() || tsv_rows != 2880) {
            std::cerr << "incomplete scalar fixture\n";
            return 1;
        }

        std::size_t records = 0, scalar_fields = 0, float_bits_ok = 0;
        std::size_t ignored_pointer_masks = 0, exported_agreement = 0;
        for (int n = 0; n < 3; ++n) {
            for (int mode = 0; mode < 2; ++mode) {
                if (counts[n][mode] != 480) {
                    std::cerr << "wrong fixture count\n";
                    return 1;
                }
                const std::string path = dir + "/native_aura_records/aura_rows_n" +
                    std::to_string(n) + "_m" + std::to_string(mode) + ".bin";
                std::ifstream file(path, std::ios::binary);
                std::string bytes((std::istreambuf_iterator<char>(file)),
                                  std::istreambuf_iterator<char>());
                if (bytes.size() != 480 * kAuraNativeRecordBytes) {
                    std::cerr << "wrong raw snapshot size\n";
                    return 1;
                }
                for (std::size_t y = 0; y < 480; ++y) {
                    std::array<std::uint8_t, kAuraNativeRecordBytes + 1> shifted{};
                    std::memcpy(shifted.data() + 1, bytes.data() + y * kAuraNativeRecordBytes,
                                kAuraNativeRecordBytes);
                    AuraNativeRowScalars got{};
                    if (!decode_native_aura_row_scalars(shifted.data() + 1,
                                                        kAuraNativeRecordBytes, got) ||
                        !fields_equal(got, expected[n][mode][y])) {
                        std::cerr << "native scalar mismatch at " << n << '/' << mode
                                  << " row " << y << '\n';
                        return 1;
                    }
                    AuraNativeRowScalars remasked{};
                    // Change only the four deliberately ignored words.
                    for (std::size_t i = 0; i < 16; ++i)
                        shifted[1 + 32 + i] ^= static_cast<std::uint8_t>(0xA5 ^ i);
                    if (!decode_native_aura_row_scalars(shifted.data() + 1,
                                                        kAuraNativeRecordBytes, remasked) ||
                        !same_bits(got, remasked)) {
                        std::cerr << "ignored native words affected scalar decode\n";
                        return 1;
                    }
                    AuraLine exported{};
                    if (!decode_native_aura_line(shifted.data() + 1,
                                                 kAuraNativeRecordBytes, exported) ||
                        exported.width_left != got.width_left ||
                        exported.width_right != got.width_right ||
                        exported.color_left != got.color_left ||
                        exported.color_right != got.color_right) {
                        std::cerr << "scalar and exported adapters disagree\n";
                        return 1;
                    }
                    ++records;
                    scalar_fields += 22;
                    float_bits_ok += 4;
                    ++ignored_pointer_masks;
                    ++exported_agreement;
                }
            }
        }

        // Invalid calls must clear every cell, not only the exported four.
        AuraNativeRowScalars out = sentinel();
        if (decode_native_aura_row_scalars(nullptr, kAuraNativeRecordBytes, out) || !is_cleared(out)) {
            std::cerr << "null record contract failed\n";
            return 1;
        }
        const std::array<std::uint8_t, kAuraNativeRecordBytes + 1> zeros{};
        out = sentinel();
        if (decode_native_aura_row_scalars(zeros.data(), 103, out) || !is_cleared(out)) {
            std::cerr << "short record contract failed\n";
            return 1;
        }
        out = sentinel();
        if (!decode_native_aura_row_scalars(zeros.data(), 105, out) || !is_cleared(out)) {
            std::cerr << "oversized valid record contract failed\n";
            return 1;
        }
        std::cout << "PASS native Aura row scalar layout: records=" << records
                  << " exact_scalar_fields=" << scalar_fields
                  << " exact_float_bits=" << float_bits_ok
                  << " ignored_pointer_masks=" << ignored_pointer_masks
                  << " exported_agreement=" << exported_agreement
                  << " invalid_contracts=2/2 oversized_contract=1 all_exact=true\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Aura scalar layout fixture failure: " << e.what() << '\n';
        return 1;
    }
}
