// Experimental R14.4 same-process cycling allocation/working-set/handle/thread probe. Not a library source,
// validator, leak detector, or production allocator. Windows x64/MSVC only.
#include "vibra/default_stream.hpp"
#include "vibra/frame.hpp"
#include "vibra/timed_default_stream.hpp"
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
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
void restart_counters() noexcept {
    peak_blocks = live;
    allocations = releases = requested = 0;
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
bool process_resources(DWORD& handles, DWORD& threads) noexcept {
    if (GetProcessHandleCount(GetCurrentProcess(), &handles) == 0) return false;
    threads = 0;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    THREADENTRY32 e{}; e.dwSize = sizeof(e);
    const DWORD owner = GetCurrentProcessId();
    if (Thread32First(snap, &e) != 0) {
        do { if (e.th32OwnerProcessID == owner) ++threads; } while (Thread32Next(snap, &e) != 0);
    }
    CloseHandle(snap);
    return true;
}
void report(const char* scenario, const char* geometry, std::uint32_t width, std::uint32_t height, std::size_t frames, const char* point,
            const mem_probe::Snapshot& s, SIZE_T working, SIZE_T private_bytes, DWORD handles, DWORD threads) {
    (void)width;
    (void)height;
    std::cout << "R14_SOAK geometry=" << geometry << " scenario=" << scenario << " point=" << point
              << " frames=" << frames
              << " live_blocks_delta=" << s.live_blocks_delta << " peak_outstanding_blocks_delta=" << s.peak_outstanding_blocks_delta
              << " allocation_calls=" << s.allocations << " release_calls=" << s.releases
              << " requested_bytes=" << s.requested << " working_set_bytes=" << working
              << " private_bytes=" << private_bytes << " handles=" << handles << " threads=" << threads << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 5) return 2;
        const std::uint32_t width = static_cast<std::uint32_t>(std::strtoul(argv[1], nullptr, 10));
        const std::uint32_t height = static_cast<std::uint32_t>(std::strtoul(argv[2], nullptr, 10));
        const std::size_t frames = static_cast<std::size_t>(std::strtoull(argv[3], nullptr, 10));
        const std::size_t cycles = static_cast<std::size_t>(std::strtoull(argv[4], nullptr, 10));
        if (width == 0 || height == 0 || frames == 0 || frames > 100000 || cycles == 0 || cycles > 1000000) return 2;
        if (cycles > static_cast<std::size_t>((std::numeric_limits<std::int64_t>::max)() / (static_cast<std::int64_t>(frames) * 400000))) return 2;
        const std::size_t bytes = static_cast<std::size_t>(width) * height * 3;
        if (bytes > (std::numeric_limits<std::size_t>::max)() / 2) return 2;
        std::vector<std::uint8_t> raw(bytes);
        for (std::size_t i = 0; i < bytes; ++i) raw[i] = static_cast<std::uint8_t>((i * 17U + 23U) & 255U);
        const auto frame = vp::Bgr24Frame::copy(raw.data(), raw.size(), width, height);
        if (!frame) return 3;
        SIZE_T working = 0, private_bytes = 0;
        DWORD handles = 0, threads = 0;
        if (!memory_bytes(working, private_bytes) || !process_resources(handles, threads)) return 4;
        const DWORD h0 = handles, t0 = threads;
        std::cout << "R14_SOAK_ENV width=" << width << " height=" << height << " frames_per_cycle=" << frames
                  << " cycles=" << cycles << " scenarios=default_stream,timed_default_stream"
                  << " working_set_bytes=" << working << " private_bytes=" << private_bytes
                  << " handles=" << handles << " threads=" << threads
                  << " reset_each_cycle=1 sampled_not_leak_proof=true\n";
        mem_probe::begin();
        std::size_t accepted_cycles = 0;
        {
            vp::DefaultStreamAnalyzer normal(width, height);
            vp::TimedDefaultStreamAnalyzer timed(width, height, 10000000.0, 0.0);
            if (!timed.start_engine(0, 0.0)) return 8;
            for (std::size_t cycle = 0; cycle < cycles; ++cycle) {
                for (std::size_t i = 0; i < frames; ++i) {
                    const std::int64_t ordinal = static_cast<std::int64_t>(cycle * frames + i + 1);
                    const double stamp = 0.04 * static_cast<double>(ordinal);
                    if (!normal.push(*frame, stamp) || !timed.push(*frame, ordinal * 400000, stamp)) return 5;
                }
                if (normal.frame_count() != frames || timed.frame_count() != frames) return 6;
                normal.reset();
                timed.reset();
                if (normal.frame_count() != 0 || timed.frame_count() != 0) return 7;
                ++accepted_cycles;
                const auto s = mem_probe::snapshot();
                if (!memory_bytes(working, private_bytes) || !process_resources(handles, threads)) return 4;
                std::cout << "R14_SOAK cycle=" << cycle + 1 << " accepted_stream_frames=" << 2 * frames
                          << " live_blocks_delta=" << s.live_blocks_delta << " peak_outstanding_blocks_delta=" << s.peak_outstanding_blocks_delta
                          << " allocation_calls=" << s.allocations << " release_calls=" << s.releases
                          << " requested_bytes=" << s.requested << " working_set_bytes=" << working << " private_bytes=" << private_bytes
                          << " handles=" << handles << " threads=" << threads << " both_reset=1\n";
            }
        }
        const auto ended = mem_probe::snapshot();
        if (!memory_bytes(working, private_bytes) || !process_resources(handles, threads)) return 4;
        mem_probe::enabled = false;
        const long long hd = static_cast<long long>(handles) - static_cast<long long>(h0);
        const long long td = static_cast<long long>(threads) - static_cast<long long>(t0);
        // Handles/threads are sampled for diagnosis only: a process-wide thread
        // snapshot need not be stable while runtime workers start or retire.
        const bool ok = ended.live_blocks_delta == 0 && accepted_cycles == cycles;
        std::cout << (ok ? "R14_SOAK_ALLOC_OK" : "R14_SOAK_INCONCLUSIVE") << " accepted_cycles=" << accepted_cycles
                  << " accepted_stream_frames=" << accepted_cycles * 2 * frames
                  << " returned_live_blocks_delta=" << ended.live_blocks_delta
                  << " allocation_calls=" << ended.allocations << " release_calls=" << ended.releases
                  << " requested_bytes=" << ended.requested << " handles_delta=" << hd
                  << " threads_delta=" << td << " sampled_resources_not_acceptance_criteria=true\n";
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "R14_SOAK_EXCEPTION " << e.what() << '\n';
        return 5;
    }
}
