#pragma once

// Optional diagnostic side channel for the default F1X spatial outputs.
// The writer retains only the latest accepted frame, keeping memory bounded
// for long videos and live streams. Its LUT is the caller-supplied identity
// index table, not a recovered vendor palette or an Aura image.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace vibra::portable::tooling {

class F1xMapDumpWriter final {
public:
    static constexpr std::size_t kLutEntries = 256;
    static constexpr std::size_t kPrefixBytes = 36;
    static constexpr std::size_t kHeaderBytes =
        kPrefixBytes + kLutEntries * sizeof(std::uint32_t);
    static constexpr std::uint32_t kVersion = 1;

    F1xMapDumpWriter(const std::string& path, std::uint32_t width,
                     std::uint32_t height)
        : width_(width), height_(height) {
        static_assert(sizeof(std::uint32_t) == 4 && sizeof(std::uint64_t) == 8,
                      "fixed-width integer layout required");
        const std::size_t w = width, h = height;
        if (path.empty()) throw std::invalid_argument("empty F1X map output path");
        if (w == 0u || h == 0u ||
            w > std::numeric_limits<std::size_t>::max() / h ||
            w * h > std::numeric_limits<std::uint32_t>::max() ||
            w * h > std::numeric_limits<std::size_t>::max() / 8u) {
            throw std::invalid_argument("F1X map dimensions are invalid or overflow");
        }
        pixel_count_ = w * h;
        respond_.assign(pixel_count_, 0u);
        alive_.assign(pixel_count_, 0u);
        stream_.open(path, std::ios::binary | std::ios::trunc);
        if (!stream_.is_open()) {
            throw std::runtime_error("cannot open F1X map output file");
        }
    }

    F1xMapDumpWriter(const F1xMapDumpWriter&) = delete;
    F1xMapDumpWriter& operator=(const F1xMapDumpWriter&) = delete;

    // frame is the zero-based TSV row which produced these maps. Both arrays
    // must contain width * height caller-owned kernel outputs. The previous
    // retained snapshot is replaced only after all arguments validate.
    void append(std::uint64_t frame,
                const std::vector<std::uint32_t>& respond,
                const std::vector<std::uint32_t>& alive) {
        if (respond.size() != pixel_count_ || alive.size() != pixel_count_) {
            throw std::invalid_argument("F1X map snapshot has the wrong size");
        }
        respond_ = respond;
        alive_ = alive;
        frame_ = frame;
        has_snapshot_ = true;
    }

    // Serialize little-endian header, identity LUT and the latest pair of
    // uint32 images. With no accepted frame the header records snapshot=0 and
    // the file contains no image payload.
    void finish() {
        if (!stream_.is_open()) return;
        const std::size_t bytes = pixel_count_ * sizeof(std::uint32_t);
        std::vector<std::uint8_t> header(kHeaderBytes, 0u);
        const char magic[8] = {'V', 'I', 'B', 'M', 'A', 'P', 'P', '1'};
        std::memcpy(header.data(), magic, 8);
        put_u32(header.data() + 8, kVersion);
        put_u32(header.data() + 12, width_);
        put_u32(header.data() + 16, height_);
        put_u32(header.data() + 20, static_cast<std::uint32_t>(pixel_count_));
        put_u64(header.data() + 24, frame_);
        put_u32(header.data() + 32, has_snapshot_ ? 1u : 0u);
        for (std::size_t i = 0; i < kLutEntries; ++i) {
            put_u32(header.data() + kPrefixBytes + i * 4u,
                    static_cast<std::uint32_t>(i));
        }
        stream_.write(reinterpret_cast<const char*>(header.data()),
                      static_cast<std::streamsize>(header.size()));
        if (has_snapshot_) {
            std::vector<std::uint8_t> payload(bytes * 2u);
            for (std::size_t i = 0; i < pixel_count_; ++i) {
                put_u32(payload.data() + i * 4u, respond_[i]);
                put_u32(payload.data() + bytes + i * 4u, alive_[i]);
            }
            stream_.write(reinterpret_cast<const char*>(payload.data()),
                          static_cast<std::streamsize>(payload.size()));
        }
        if (!stream_) throw std::runtime_error("cannot write F1X map output file");
        stream_.flush();
        if (!stream_) throw std::runtime_error("cannot flush F1X map output file");
        stream_.close();
        if (stream_.fail()) throw std::runtime_error("cannot close F1X map output file");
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

    std::uint32_t width_;
    std::uint32_t height_;
    std::size_t pixel_count_ = 0;
    std::uint64_t frame_ = std::numeric_limits<std::uint64_t>::max();
    bool has_snapshot_ = false;
    std::vector<std::uint32_t> respond_;
    std::vector<std::uint32_t> alive_;
    std::ofstream stream_;
};

} // namespace vibra::portable::tooling
