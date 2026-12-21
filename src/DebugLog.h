#pragma once
// Writes to a per-process log file under log/ in the working directory.
#include "platform/WindowsCompat.h"
#include <atomic>
#include <charconv>
#include <cerrno>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <mutex>
#if defined(_WIN32) || RO_PLATFORM_WINDOWS
#include <share.h>
#include <direct.h>
#else
#include <sys/stat.h>
#endif

enum DebugLogFlag : unsigned int {
    DebugLogInfo = 1u << 0,
    DebugLogActors = 1u << 1,
    DebugLogEffects = 1u << 2,
    DebugLogGameplay = 1u << 3,
    DebugLogPerformance = 1u << 4,
    DebugLogReplay = 1u << 5,
};

inline std::atomic<unsigned int> g_debugLogFlags{0};

inline void SetDebugLogFlags(unsigned int flags)
{
    g_debugLogFlags.store(flags, std::memory_order_relaxed);
}

inline void EnableDebugLogFlags(unsigned int flags)
{
    g_debugLogFlags.fetch_or(flags, std::memory_order_relaxed);
}

inline bool DebugLogEnabled(unsigned int flag)
{
    const unsigned int flags = g_debugLogFlags.load(std::memory_order_relaxed);
    return (flags & (DebugLogInfo | flag)) != 0;
}

inline bool DebugLogMessageEnabled(const char* fmt)
{
    const unsigned int flags = g_debugLogFlags.load(std::memory_order_relaxed);
    if (flags & DebugLogInfo) return true;
    if (flags == 0) return false;
    if (std::strncmp(fmt, "[ActorTrace]", 12) == 0
        || std::strncmp(fmt, "[ActorMove]", 11) == 0) return (flags & DebugLogActors) != 0;
    if (std::strncmp(fmt, "[WorldEffect]", 13) == 0
        || std::strncmp(fmt, "[SkillWave]", 11) == 0) return (flags & DebugLogEffects) != 0;
    if (std::strncmp(fmt, "[GameMode] frame=", 17) == 0) return (flags & DebugLogPerformance) != 0;
    if (std::strncmp(fmt, "[GameMode]", 10) == 0
        || std::strncmp(fmt, "[Net]", 5) == 0) return (flags & DebugLogGameplay) != 0;
    if (std::strncmp(fmt, "[ViewPerfHiRes]", 15) == 0
        || std::strncmp(fmt, "[GameModePerfHiRes]", 19) == 0
        || std::strncmp(fmt, "[OverlayPerfHiRes]", 18) == 0
        || std::strncmp(fmt, "[QtSync]", 8) == 0
        || std::strncmp(fmt, "[QtUiPerf]", 10) == 0
        || std::strncmp(fmt, "[View]", 6) == 0) return (flags & DebugLogPerformance) != 0;
    if (std::strncmp(fmt, "[REPLAY]", 8) == 0) return (flags & DebugLogReplay) != 0;
    return false;
}

// Only batch while the client is running with a stable working directory.
// Standalone tools, early startup and late shutdown retain immediate writes.
class DebugLogBatch {
public:
    DebugLogBatch() { std::lock_guard<std::mutex> guard(lock); active = this; }
    DebugLogBatch(const DebugLogBatch&) = delete;
    ~DebugLogBatch() {
        std::lock_guard<std::mutex> guard(lock);
        active = nullptr;
        if (file) std::fclose(file);
    }

    static void append(const char* path, const char* line, DWORD tick, bool urgent) {
        std::lock_guard<std::mutex> guard(lock);
        FILE* file = active ? active->file : nullptr;
        if (!file) {
            const auto openLog = [path]() {
#if defined(_WIN32) || RO_PLATFORM_WINDOWS
                // Keep the log readable during the session.
                return _fsopen(path, "a", _SH_DENYWR);
#else
                return std::fopen(path, "a");
#endif
            };
            file = openLog();
            if (!file && errno == ENOENT) {
#if defined(_WIN32) || RO_PLATFORM_WINDOWS
                _mkdir("log");
#else
                mkdir("log", 0755);
#endif
                file = openLog();
            }
            if (!file) return;
            if (active) {
                active->file = file;
                std::setvbuf(file, nullptr, _IOFBF, 32768);
            }
        }
        std::fputs(line, file);
        if (!active) {
            std::fclose(file);
        } else if (urgent || tick - active->lastFlush >= 250) {
            std::fflush(file);
            active->lastFlush = tick;
        }
    }

private:
    inline static std::mutex lock;
    inline static DebugLogBatch* active = nullptr;
    FILE* file = nullptr;
    DWORD lastFlush = 0;
};

inline void DbgLogWrite(const char* fmt, va_list args, bool urgent = false)
{
    // The path stays relative so tools changing directories still log locally.
    struct LogIdentity {
        char path[MAX_PATH]{};
        char prefix[48]{};
        size_t length = 0;
        LogIdentity() {
            const auto pid = static_cast<unsigned long>(GetCurrentProcessId());
            _snprintf_s(path, sizeof(path), _TRUNCATE, "log/debug_midgard_%lu.log", pid);
            _snprintf_s(prefix, sizeof(prefix), _TRUNCATE, "[pid:%lu t:", pid);
            length = std::strlen(prefix);
        }
    };
    static const LogIdentity identity;
    const DWORD tick = GetTickCount();
    char line[1152];
    std::memcpy(line, identity.prefix, identity.length);
    auto* out = std::to_chars(line + identity.length, line + 120,
        static_cast<unsigned long>(tick)).ptr;
    *out++ = ']';
    *out++ = ' ';
    _vsnprintf_s(out, 1024, _TRUNCATE, fmt, args);
    OutputDebugStringA(line);
    DebugLogBatch::append(identity.path, line, tick, urgent);
}

inline void DbgLog(const char* fmt, ...)
{
    if (!DebugLogMessageEnabled(fmt)) return;
    va_list args;
    va_start(args, fmt);
    DbgLogWrite(fmt, args);
    va_end(args);
}

// For diagnostics whose call sites already check their own opt-in setting.
inline void DbgAlways(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    DbgLogWrite(fmt, args, true);
    va_end(args);
}

inline void DbgError(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    DbgLogWrite(fmt, args, true);
    va_end(args);
}
