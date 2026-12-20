#pragma once

#include <csignal>
#include <initializer_list>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/ucontext.h>
#include <unistd.h>

namespace ro::crash {
inline char reportPath[128]{};

// The process may be inside the allocator or a logger. Use only a fixed-size
// buffer and async-signal-safe operations, then preserve OS crash reporting.
inline void Report(int signal, siginfo_t* info, void* context)
{
    char bytes[512];
    auto* out = bytes;
    const auto field = [&](const char* key, std::uintptr_t value) {
        while (*key) *out++ = *key++;
        *out++ = '=';
        *out++ = '0';
        *out++ = 'x';
        for (int i = sizeof(value)*8-4; i >= 0; i -= 4)
            *out++ = "0123456789abcdef"[(value >> i) & 15];
        *out++ = '\n';
    };
    field("pid", getpid());
    field("signal", signal);
    field("code", info->si_code);
    if (signal == SIGSEGV || signal == SIGBUS || signal == SIGILL || signal == SIGFPE)
        field("address", reinterpret_cast<std::uintptr_t>(info->si_addr));
    const auto* cpu = &static_cast<ucontext_t*>(context)->uc_mcontext;
#if defined(__APPLE__) && defined(__aarch64__)
    field("pc", (*cpu)->__ss.__pc);
    field("sp", (*cpu)->__ss.__sp);
#elif defined(__APPLE__) && defined(__x86_64__)
    field("pc", (*cpu)->__ss.__rip);
    field("sp", (*cpu)->__ss.__rsp);
#elif defined(__linux__) && defined(__x86_64__)
    field("pc", cpu->gregs[REG_RIP]);
    field("sp", cpu->gregs[REG_RSP]);
#elif defined(__linux__) && defined(__aarch64__)
    field("pc", cpu->pc);
    field("sp", cpu->sp);
#endif
    mkdir("crash-dumps", 0700);
    const int fd = open(reportPath, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (fd >= 0) {
        const auto written = write(fd, bytes, out - bytes);
        (void)written;
        close(fd);
    }
    raise(signal);
}

inline void Install()
{
    std::snprintf(reportPath, sizeof(reportPath), "crash-dumps/open-midgard-crash-%lld-pid%ld.txt",
        static_cast<long long>(std::time(nullptr)), static_cast<long>(getpid()));
    struct sigaction action{};
    action.sa_sigaction = Report;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    for (int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) {
        struct sigaction previous{};
        if (sigaction(signal, nullptr, &previous) == 0 && previous.sa_handler == SIG_DFL)
            sigaction(signal, &action, nullptr);
    }
}
}
