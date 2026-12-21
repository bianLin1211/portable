#include "vibra/frame.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using vibra::portable::Bgr24Frame;
using vibra::portable::mask_mono8_blocks32;
using vibra::portable::mono8_masked_from_bgr24;

static int fail(const std::string& message) {
    std::cerr << "FAIL native mask: " << message << "\n";
    return 1;
}

static bool unhex(const std::string& hex, std::vector<std::uint8_t>& out) {
    if ((hex.size() & 1u) != 0) return false;
    out.clear();
    out.reserve(hex.size() / 2);
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const int hi = nibble(hex[i]);
        const int lo = nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return true;
}

static std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos) {
            out.push_back(line.substr(start));
            return out;
        }
        out.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_native_mask TESTDATA_DIR");
    const std::string path = std::string(argv[1]) + "/native_upstream_mask_vectors.tsv";
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail("cannot open frozen native vector table");
    std::string line;
    if (!std::getline(input, line) ||
        line != "routine\tcount\tinput_hex\tmask_hex\tinitial_hex\toutput_hex") {
        return fail("unexpected table header");
    }
    std::size_t rows = 0, bgr_rows = 0, block_rows = 0, calls = 0;
    std::size_t output_bytes = 0, prefix_bytes = 0, tail_bytes = 0, guards = 0;
    while (std::getline(input, line)) {
        if (line.empty()) return fail("unexpected blank row");
        const auto f = fields(line);
        if (f.size() != 6) return fail("row does not have six fields");
        const std::string& routine = f[0];
        std::size_t end = 0;
        const unsigned long parsed = std::stoul(f[1], &end, 10);
        if (f[1].empty() || end != f[1].size() || parsed > 400000u) {
            return fail("invalid count");
        }
        const std::size_t count = parsed;
        std::vector<std::uint8_t> source, mask, initial, native_output;
        if (!unhex(f[2], source) || !unhex(f[3], mask) || !unhex(f[5], native_output) ||
            (!f[4].empty() && !unhex(f[4], initial))) {
            return fail("invalid hexadecimal field");
        }
        ++rows;
        if (routine == "bgr24_mask") {
            ++bgr_rows;
            if (f[4].size() != 0 || source.size() != count * 3 ||
                mask.size() != count || native_output.size() != count) {
                return fail("invalid bgr row dimensions");
            }
            if (count == 0) continue;
            auto frame = Bgr24Frame::copy(source.data(), source.size(),
                                         static_cast<std::uint32_t>(count), 1);
            if (!frame) return fail("valid native BGR row was rejected");
            const auto got = mono8_masked_from_bgr24(*frame, mask.data(), mask.size());
            if (!got || *got != native_output) {
                return fail("bgr24 masked output differs from native capture at count " +
                            std::to_string(count));
            }
            ++calls;
            output_bytes += count;
        } else if (routine == "mono8_blocks32") {
            ++block_rows;
            if ((count & 16u) != 0 || source.size() != count || mask.size() != count ||
                native_output.size() != count || f[4].size() != count * 2) {
                return fail("invalid mono row dimensions or unsafe native count");
            }
            if (count == 0) {
                std::uint8_t dummy_input = 0x5au, dummy_mask = 0xa5u, dummy_dest = 0x3cu;
                std::size_t written = 7;
                if (!mask_mono8_blocks32(&dummy_input, &dummy_mask, 0, &dummy_dest, written) ||
                    written != 0 || dummy_dest != 0x3cu) {
                    return fail("zero-length no-op contract differs");
                }
                ++calls;
                continue;
            }
            std::vector<std::uint8_t> destination(count + 32, 0xa5u);
            std::size_t written = 7;
            if (!mask_mono8_blocks32(source.data(), mask.data(), count, destination.data(), written)) {
                return fail("safe native block count rejected");
            }
            const std::size_t prefix = count & ~std::size_t{31};
            if (written != prefix ||
                !std::equal(destination.begin(), destination.begin() + count, native_output.begin()) ||
                !std::all_of(destination.begin() + count, destination.end(),
                             [](std::uint8_t v) { return v == 0xa5u; })) {
                return fail("block mask prefix, preserved tail, or guard differs at count " +
                            std::to_string(count));
            }
            ++calls;
            output_bytes += count;
            prefix_bytes += prefix;
            tail_bytes += count - prefix;
            guards += 32;
        } else {
            return fail("unknown routine row");
        }
    }
    if (!input.eof()) return fail("failed while reading vector table");
    if (rows != 43 || bgr_rows != 24 || block_rows != 19 || calls != 42 ||
        output_bytes != 310413 || prefix_bytes != 308672 || tail_bytes != 88) {
        return fail("native matrix counts or byte totals differ");
    }

    std::vector<std::uint8_t> src(64, 0xabu), mask(64, 0x3du), dst(128, 0xa5u);
    const std::size_t unsafe[] = {16, 17, 31, 48, 49, 63, 80, 95, 112, 127, 144, 272};
    for (std::size_t count : unsafe) {
        std::size_t written = 7;
        if (mask_mono8_blocks32(src.data(), mask.data(), count, dst.data(), written) ||
            written != 0 || !std::all_of(dst.begin(), dst.end(),
                                         [](std::uint8_t v) { return v == 0xa5u; })) {
            return fail("unsafe native vector count was not rejected cleanly");
        }
    }
    std::size_t written = 9;
    if (mask_mono8_blocks32(nullptr, mask.data(), 64, dst.data(), written) ||
        written != 0 || mask_mono8_blocks32(src.data(), nullptr, 64, dst.data(), written) ||
        written != 0 || mask_mono8_blocks32(src.data(), mask.data(), 64, nullptr, written) ||
        written != 0 || mask_mono8_blocks32(nullptr, nullptr, 0, nullptr, written) ||
        written != 0 || !std::all_of(dst.begin(), dst.end(),
                                     [](std::uint8_t v) { return v == 0xa5u; })) {
        return fail("null pointer contract did not fail closed");
    }

    std::cout << "PASS native_upstream_mask rows=" << rows
              << " bgr_rows=" << bgr_rows << " block_rows=" << block_rows
              << " portable_calls=" << calls << " exact_output_bytes=" << output_bytes
              << " block_prefix_bytes=" << prefix_bytes << " untouched_tail_bytes=" << tail_bytes
              << " guard_bytes=" << guards << " unsafe_counts_rejected=12/12"
              << " null_contracts=4/4 all_exact=true\n";
    return 0;
}
