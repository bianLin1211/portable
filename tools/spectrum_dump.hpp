#pragma once

// Optional diagnostic side channel for the two command-line integration
// drivers. It serializes only already-computed FrameSpectrum128 fields; it does
// not change the numerical kernels or make the frequency histogram an Aura
// width histogram.

#include "vibra/frame_spectrum.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace vibra::portable::tooling {

class SpectrumDumpWriter final {
public:
    static constexpr std::size_t kHeaderBytes = 24;
    static constexpr std::size_t kRecordBytes =
        8 + kFrameSpectrumBins * 4 + kFrequencyHistogramBins * 4 +
        kFrequencyHistogramBins * 4;
    static constexpr std::uint32_t kVersion = 1;

    explicit SpectrumDumpWriter(const std::string& path) {
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
                      "binary32 IEEE-754 float required");
        static_assert(sizeof(std::int32_t) == 4 && sizeof(std::uint64_t) == 8,
                      "fixed-width integer layout required");
        if (path.empty()) throw std::invalid_argument("empty spectrum output path");
        stream_.open(path, std::ios::binary | std::ios::trunc);
        if (!stream_.is_open()) {
            throw std::runtime_error("cannot open spectrum output file");
        }
        std::array<std::uint8_t, kHeaderBytes> header{};
        const char magic[8] = {'V', 'I', 'B', 'S', 'P', '6', '4', '\0'};
        std::memcpy(header.data(), magic, 8);
        put_u32(header.data() + 8, kVersion);
        put_u32(header.data() + 12, static_cast<std::uint32_t>(kFrameSpectrumBins));
        put_u32(header.data() + 16,
                static_cast<std::uint32_t>(kFrequencyHistogramBins));
        put_u32(header.data() + 20, static_cast<std::uint32_t>(kRecordBytes));
        stream_.write(reinterpret_cast<const char*>(header.data()),
                      static_cast<std::streamsize>(header.size()));
        check_stream();
    }

    SpectrumDumpWriter(const SpectrumDumpWriter&) = delete;
    SpectrumDumpWriter& operator=(const SpectrumDumpWriter&) = delete;

    // frame is the zero-based index of the TSV row which produced spectrum.
    // Only call for rows where DefaultStreamAnalyzer::analyze_spectrum returned
    // true. Binary32 values are serialized from their exact stored bits.
    void append(std::uint64_t frame, const FrameSpectrum128& spectrum) {
        std::array<std::uint8_t, kRecordBytes> record{};
        std::size_t at = 0;
        put_u64(record.data(), frame);
        at = 8;
        for (float value : spectrum.normalized_magnitude) {
            put_f32(record.data() + at, value);
            at += 4;
        }
        for (float value : spectrum.histogram.normalized) {
            put_f32(record.data() + at, value);
            at += 4;
        }
        for (std::int32_t value : spectrum.histogram.scaled_permille) {
            put_u32(record.data() + at, static_cast<std::uint32_t>(value));
            at += 4;
        }
        stream_.write(reinterpret_cast<const char*>(record.data()),
                      static_cast<std::streamsize>(record.size()));
        check_stream();
    }

    void finish() {
        if (!stream_.is_open()) return;
        stream_.flush();
        if (!stream_) throw std::runtime_error("cannot flush spectrum output file");
        stream_.close();
        if (stream_.fail()) throw std::runtime_error("cannot close spectrum output file");
    }

private:
    static void put_u32(std::uint8_t* destination, std::uint32_t value) {
        destination[0] = static_cast<std::uint8_t>(value & 0xffu);
        destination[1] = static_cast<std::uint8_t>((value >> 8) & 0xffu);
        destination[2] = static_cast<std::uint8_t>((value >> 16) & 0xffu);
        destination[3] = static_cast<std::uint8_t>((value >> 24) & 0xffu);
    }

    static void put_u64(std::uint8_t* destination, std::uint64_t value) {
        for (unsigned shift = 0; shift != 64; shift += 8) {
            *destination++ = static_cast<std::uint8_t>((value >> shift) & 0xffu);
        }
    }

    static void put_f32(std::uint8_t* destination, float value) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        put_u32(destination, bits);
    }

    void check_stream() {
        if (!stream_) throw std::runtime_error("cannot write spectrum output file");
    }

    std::ofstream stream_;
};

}  // namespace vibra::portable::tooling
