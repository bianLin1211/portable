// Experimental R14.3 allocation/working-set probe. Not a library source,
// validator, leak detector, or production allocator. Windows x64/MSVC only.
#include "vibra/default_stream.hpp"
#include "vibra/frame.hpp"
#include <windows.h>
#include <psapi.h>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <vector>

namespace mem_probe {
volatile bool enabled = false;
std::size_t live = 0;
std::size_t baseline = 0;
std::size_t peak_blocks = 0;
std::size_t allocations = 0;
std::size_t releases = 0;
std::size_t requested = 0;

void* allocate(std::size_t n) {
    void* p = std::malloc(n == 0 ? 1 : n);
    if (p == nullptr) throw std::bad_alloc();
    ++live;
    if (enabled) {
        ++allocations;
        requested += n;
        if (live > peak_blocks) peak_blocks = live;
    }
    return p;
}
void release(void* p) noexcept {
    if (p != nullptr) {
        std::free(p);
        --live;
        if (enabled) ++releases;
    }
}
void begin() noexcept {
    baseline = live;
    peak_blocks = live;
    allocations = releases = requested = 0;
    enabled = true;
}
struct Snapshot { std::size_t live_blocks_delta, peak_outstanding_blocks_delta, allocations, releases, requested; };
Snapshot snapshot() noexcept {
    return {live - baseline, peak_blocks - baseline, allocations, releases, requested};
}
} // namespace mem_probe

void* operator new(std::size_t n) { return mem_probe::allocate(n); }
void* operator new[](std::size_t n) { return mem_probe::allocate(n); }
void operator delete(void* p) noexcept { mem_probe::release(p); }
void operator delete[](void* p) noexcept { mem_probe::release(p); }
void operator delete(void* p, std::size_t) noexcept { mem_probe::release(p); }
void operator delete[](void* p, std::size_t) noexcept { mem_probe::release(p); }

namespace {
namespace vp = vibra::portable;

bool memory_bytes(SIZE_T& working, SIZE_T& private_bytes) noexcept {
    PROCESS_MEMORY_COUNTERS_EX c{};
    c.cb = sizeof(c);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof(c)) == 0) return false;
    working = c.WorkingSetSize;
    private_bytes = c.PrivateUsage;
    return true;
}
void report(const char* geometry, std::uint32_t width, std::uint32_t height, std::size_t frames, const char* point,
            const mem_probe::Snapshot& s, SIZE_T working, SIZE_T private_bytes) {
    std::cout << "R14_MEMORY_CONFIG width=" << width << " height=" << height
              << " frames=" << frames << '\n';
    std::cout << "R14_MEMORY geometry=" << geometry << " point=" << point
              << " live_blocks_delta=" << s.live_blocks_delta << " peak_outstanding_blocks_delta=" << s.peak_outstanding_blocks_delta
              << " allocation_calls=" << s.allocations << " release_calls=" << s.releases
              << " requested_bytes=" << s.requested << " working_set_bytes=" << working
              << " private_bytes=" << private_bytes << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 4) return 2;
        const std::uint32_t width = static_cast<std::uint32_t>(std::strtoul(argv[1], nullptr, 10));
        const std::uint32_t height = static_cast<std::uint32_t>(std::strtoul(argv[2], nullptr, 10));
        const std::size_t frames = static_cast<std::size_t>(std::strtoull(argv[3], nullptr, 10));
        if (width == 0 || height == 0 || frames == 0 || frames > 1000000) return 2;
        const std::size_t bytes = static_cast<std::size_t>(width) * height * 3;
        if (bytes > (std::numeric_limits<std::size_t>::max)() / 2) return 2;
        std::vector<std::uint8_t> raw(bytes);
        for (std::size_t i = 0; i < bytes; ++i) raw[i] = static_cast<std::uint8_t>((i * 17U + 23U) & 255U);
        const auto frame = vp::Bgr24Frame::copy(raw.data(), raw.size(), width, height);
        if (!frame) return 3;
        const std::string geometry = std::to_string(width) + "x" + std::to_string(height);
        SIZE_T working = 0, private_bytes = 0;
        if (!memory_bytes(working, private_bytes)) return 4;
        std::cout << "R14_MEMORY_ENV pointer_bits=" << (sizeof(void*) * 8)
                  << " allocator=msvc_crt_malloc_override"
                  << " working_set_bytes=" << working << " private_bytes=" << private_bytes
                  << " not_a_leak_proof=true\n";
        mem_probe::begin();
        {
            vp::DefaultStreamAnalyzer analyzer(width, height);
            report(geometry.c_str(), width, height, frames, "after_construct", mem_probe::snapshot(), working, private_bytes);
            std::size_t accepted = 0;
            for (std::size_t i = 0; i < frames; ++i) {
                auto result = analyzer.push(*frame, 0.04 * static_cast<double>(i + 1));
                if (!result) return 5;
                ++accepted;
            }
            if (analyzer.frame_count() != frames) return 6;
            report(geometry.c_str(), width, height, frames, "after_frames", mem_probe::snapshot(), working, private_bytes);
            const std::size_t before_reset = mem_probe::snapshot().live_blocks_delta;
            analyzer.reset();
            if (analyzer.frame_count() != 0) return 7;
            const auto at_reset = mem_probe::snapshot();
            report(geometry.c_str(), width, height, frames, "after_reset", at_reset, working, private_bytes);
            std::cout << "R14_RESET retained_live_blocks=" << (at_reset.live_blocks_delta > before_reset ? at_reset.live_blocks_delta - before_reset : 0)
                      << " live_before=" << before_reset << " live_after=" << at_reset.live_blocks_delta
                      << " frames_accepted=" << accepted << " frame_count_zero=" << (analyzer.frame_count() == 0 ? 1 : 0) << '\n';
        }
        const auto destroyed = mem_probe::snapshot();
        working = private_bytes = 0;
        if (!memory_bytes(working, private_bytes)) return 4;
        report(geometry.c_str(), width, height, frames, "after_destroy", destroyed, working, private_bytes);
        mem_probe::enabled = false;
        std::cout << (destroyed.live_blocks_delta == 0 ? "R14_MEMORY_OK" : "R14_MEMORY_INCONCLUSIVE")
                  << " returned_live_blocks_delta=" << destroyed.live_blocks_delta
                  << " allocation_release_balanced=" << (destroyed.live_blocks_delta == 0 ? "true" : "false")
                  << " scope=default_stream_only_640x480_or_160x120_synthetic\n";
        return destroyed.live_blocks_delta == 0 ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "R14_MEMORY_EXCEPTION " << e.what() << '\n';
        return 5;
    }
}
