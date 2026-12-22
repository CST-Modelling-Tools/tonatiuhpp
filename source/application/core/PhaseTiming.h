#pragma once

// Diagnostic build only. In ordinary builds the macros expand to no-ops;
// no clock, storage, output, or runtime enablement check is introduced.
#ifdef TONATIUHPP_PHASE_TIMING
#include <chrono>
#include <cstdio>

namespace TonatiuhPhaseTiming
{
class Timer final
{
public:
    void begin(const char* label) noexcept
    {
        m_label = label;
        m_start = std::chrono::steady_clock::now();
    }

    void finish() noexcept
    {
        if (!m_label)
            return;
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - m_start).count();
        // One stdio call per phase; diagnostics are separate from scientific
        // stdout and result files. Integer nanoseconds are locale independent.
        std::fprintf(stderr, "phase_timing: %s elapsed_ns=%lld\n",
            m_label, static_cast<long long>(elapsed));
        m_label = nullptr;
    }

private:
    const char* m_label = nullptr;
    std::chrono::steady_clock::time_point m_start{};
};

class Scope final
{
public:
    explicit Scope(const char* label) noexcept { m_timer.begin(label); }
    ~Scope() noexcept { finish(); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    void finish() noexcept { m_timer.finish(); }

private:
    Timer m_timer;
};
}

#define TONATIUHPP_PHASE_SCOPE(variable, label) TonatiuhPhaseTiming::Scope variable(label)
#define TONATIUHPP_PHASE_END(variable) variable.finish()
#else
#define TONATIUHPP_PHASE_SCOPE(variable, label) ((void)0)
#define TONATIUHPP_PHASE_END(variable) ((void)0)
#endif
