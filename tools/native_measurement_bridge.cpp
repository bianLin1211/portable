// Windows-only, opt-in reference runner for the installed vendor high-level API.
// This is NOT a portable measurement implementation. It replaces the vendor
// console's callbacks just to retain the raw M_XML and HIST_H payloads emitted
// by the unchanged vendor engine. The caller must use the vendor run directory
// as its working directory and dismiss the vendor debug-runtime assertion dialogs.
#include <windows.h>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include "CViEngineExAPI.h"

namespace {
std::mutex g_log_mutex;
std::wofstream g_log;
ULONGLONG g_t0 = GetTickCount64();
void log_line(const std::wstring& s) {
    std::lock_guard<std::mutex> guard(g_log_mutex);
    if (!g_log.is_open()) return;
    g_log << L"[" << GetTickCount64() - g_t0 << L" ms] " << s << L"\n";
    g_log.flush();
}
std::wstring from_ptr(const wchar_t* p) { return p ? std::wstring(p) : std::wstring(L"<null>"); }

std::mutex g_capture_mutex;
std::filesystem::path g_directory;
bool g_m_written = false;
unsigned long long g_m_bytes = 0;
unsigned long long g_h_calls = 0;
unsigned long long g_h_bytes = 0;
constexpr unsigned long long kMaximumCaptureBytes = 64ULL * 1024ULL * 1024ULL;

bool write_whole_file(const std::filesystem::path& path, const void* data, int count) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(static_cast<const char*>(data), count);
    out.close();
    return static_cast<bool>(out);
}
}  // namespace

class ReferenceConsole final : public CViEngineExAPI {
public:
    float m_tVideo = -1.0f;
    float m_tStart = 1.0f;
    int m_action_id = -1;
    int m_period_id = -1;
    int m_progress_id = -1;
    int m_time_id = -1;
    int m_nframe_id = -1;
    ~ReferenceConsole() { log_line(L"dtor"); }

    bool Start() override {
        const bool ok = CViEngineExAPI::Start();
        log_line(L"base Start returned " + std::to_wstring(ok));
        return ok;
    }
    void Stop() override {
        CViEngineExAPI::Stop();
        log_line(L"base Stop returned");
    }
    bool canWrite(const wchar_t* tag) override {
        (void)tag;
        return true;
    }
    bool WriteFile(const wchar_t* tag, const void* buffer, int count, bool locked) override {
        if (!tag || !buffer || count < 0 || count > 64 * 1024 * 1024) return false;
        const std::wstring name(tag);
        if (name != L"M_XML" && name != L"HIST_H") return true;
        std::lock_guard<std::mutex> guard(g_capture_mutex);
        try {
            if (name == L"M_XML") {
                if (g_m_written) return false;
                if (!write_whole_file(g_directory / L"native_M.xml.partial", buffer, count)) return false;
                g_m_written = true;
                g_m_bytes = static_cast<unsigned long long>(count);
                log_line(L"M_XML retained bytes=" + std::to_wstring(count) + L" lock=" + std::to_wstring(locked));
                return true;
            }
            if (count == 0) return true;
            if (g_h_bytes + static_cast<unsigned long long>(count) > kMaximumCaptureBytes) return false;
            std::ofstream out(g_directory / L"native_hist_h_callback_stream.txt.partial",
                              std::ios::binary | (g_h_calls == 0 ? std::ios::trunc : std::ios::app));
            if (!out) return false;
            out.write(static_cast<const char*>(buffer), count);
            out.close();
            if (!out) return false;
            ++g_h_calls;
            g_h_bytes += static_cast<unsigned long long>(count);
            return true;
        } catch (...) {
            log_line(L"callback storage raised an exception");
            return false;
        }
    }
    bool GetBasePath(wchar_t* path, int max_chars) override {
        if (!path || max_chars <= 0) return false;
        const std::wstring parent = g_directory.wstring();
        if (parent.size() + 1 > static_cast<std::size_t>(max_chars)) return false;
        wcscpy_s(path, max_chars, parent.c_str());
        return true;
    }
    bool GetItemBasePath(int, wchar_t*, int) override { return false; }
    bool GetSessionFilePath(const wchar_t*, wchar_t*, int) override { return false; }
    bool NewItemName(const wchar_t*, wchar_t* name, int max_chars) override {
        if (name && max_chars > 0) name[0] = 0;
        return true;
    }
    void OnNewVar(int, int) override {}

    void Configure() {
        PutVar((int)1, L"VI_FILTER_FPSDIV_RQST");
        PutVar(5.0f, L"VI_VAR_FPSMAXR");
        PutVar(30.0f, L"VI_VAR_FPSMAXF");
        PutVar((int)0, L"VI_MODE_RESULT");
        PutVar((int)0, L"VI_MODE_AURA");
        PutVar((int)1, L"VI_INFO_AI_LIVE");
        PutVar((int)1, L"VI_INFO_QTEST");
        PutVar((int)1, L"VI_FACE_ENABLE");
        PutVar((int)0, L"VI_INFO_AI_LIVE");
    }
    bool ready() {
        const float t = GetVarF1(m_time_id);
        if (t < m_tVideo) return false;
        const wchar_t* status = GetLicense(L"STATUS");
        if (!status || _wtoi(status) != 1) return false;
        m_tVideo = t;
        return true;
    }
};

int wmain(int argc, wchar_t** argv) {
    if (argc != 7) return 2;
    // video, output directory, start seconds, period seconds, timeout seconds, log path
    try {
        g_directory = std::filesystem::absolute(argv[2]);
        if (!std::filesystem::is_directory(g_directory)) return 3;
        g_log.open(std::filesystem::path(argv[6]), std::ios::out | std::ios::trunc);
        if (!g_log.is_open()) return 4;
        const float start = static_cast<float>(_wtof(argv[3]));
        const float period = static_cast<float>(_wtof(argv[4]));
        const float timeout_seconds = static_cast<float>(_wtof(argv[5]));
        if (!(start >= 0.0f) || !(period > 0.0f) || !(timeout_seconds >= 1.0f && timeout_seconds <= 600.0f)) return 5;
        ReferenceConsole engine;
        engine.m_tStart = start;
        const bool started = engine.Start();
        log_line(L"Start=" + std::to_wstring(started));
        if (!started) { engine.Stop(); return 10; }
        engine.Configure();
        engine.m_tVideo = -1.0f;
        engine.PutVar(period, L"VI_INFO_M_PERIOD");
        engine.m_action_id = engine.Tag2Id(L"ID_ACTION_MEASUREMENT");
        engine.m_period_id = engine.Tag2Id(L"VI_INFO_M_PERIOD");
        engine.m_progress_id = engine.Tag2Id(L"VI_INFO_M_PROGRESS");
        engine.m_time_id = engine.Tag2Id(L"VI_INFO_TIME_VIDEO");
        engine.m_nframe_id = engine.Tag2Id(L"VI_VAR_NFRAME");
        const int opened = engine.OpenDocument(argv[1]);
        log_line(L"OpenDocument=" + std::to_wstring(opened));
        const auto wall0 = std::chrono::steady_clock::now();
        bool pulsed = false;
        bool session_started = false;
        unsigned long long polls = 0;
        if (opened == 0) {
            while (std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count() < timeout_seconds) {
                const float t = engine.GetVarF1(engine.m_time_id);
                const float progress = engine.GetVarF1(engine.m_progress_id);
                const bool ready = engine.ready();
                int enabled = 0, started_action = 0;
                engine.menuStatus(engine.m_action_id, enabled, started_action);
                if ((polls++ % 20) == 0)
                    log_line(L"poll time=" + std::to_wstring(t) + L" progress=" + std::to_wstring(progress));
                if (!ready) break;
                if (enabled && !started_action && t > engine.m_tStart && !pulsed) {
                    pulsed = true;
                    engine.menuAction(engine.m_action_id);
                    log_line(L"action pulsed");
                } else if (pulsed && started_action) {
                    session_started = true;
                }
                if (pulsed && !engine.IsSessionStarted()) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
        const unsigned long long elapsed_ms = GetTickCount64() - g_t0;
        engine.Stop();
        std::lock_guard<std::mutex> guard(g_capture_mutex);
        log_line(L"finished polls=" + std::to_wstring(polls) + L" start=" + std::to_wstring(started) +
                 L" pulsed=" + std::to_wstring(pulsed) + L" session_started=" + std::to_wstring(session_started) +
                 L" M=" + std::to_wstring(g_m_bytes) + L" HIST_H_calls=" + std::to_wstring(g_h_calls) +
                 L" HIST_H_bytes=" + std::to_wstring(g_h_bytes) + L" elapsed_ms=" + std::to_wstring(elapsed_ms));
        if (!pulsed || g_m_bytes == 0 || g_h_bytes == 0) return 11;
        const auto m_partial = g_directory / L"native_M.xml.partial";
        const auto m_final = g_directory / L"native_M.xml";
        const auto h_partial = g_directory / L"native_hist_h_callback_stream.txt.partial";
        const auto h_final = g_directory / L"native_hist_h_callback_stream.txt";
        if (!MoveFileExW(m_partial.c_str(), m_final.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 12;
        if (!MoveFileExW(h_partial.c_str(), h_final.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 13;
        return 0;
    } catch (...) {
        log_line(L"fatal C++ exception");
        return 14;
    }
}
