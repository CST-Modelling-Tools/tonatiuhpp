#pragma once

// Diagnostic build only. Disabled builds contain no clocks, counters, I/O,
// environment checks or extra function calls at these instrumentation sites.
#ifdef TONATIUHPP_CONSTRUCTION_TIMING
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace TonatiuhConstructionTiming
{
using Clock = std::chrono::steady_clock;

inline bool enabled() noexcept
{
    static const char* value = std::getenv("TONATIUHPP_CONSTRUCTION_DIAGNOSTICS");
    static const bool active = value && value[0] == '1' && value[1] == '\0';
    return active;
}

inline long long elapsed(Clock::time_point start) noexcept
{
    return static_cast<long long>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

class Scope final
{
public:
    explicit Scope(const char* label) noexcept : m_label(enabled() ? label : nullptr)
    {
        if (m_label) {
            std::fprintf(stderr, "construction_phase: %s begin\n", m_label);
            std::fflush(stderr);
            m_start = Clock::now();
        }
    }

    ~Scope() noexcept { finish(); }
    void finish() noexcept
    {
        if (m_label) {
            std::fprintf(stderr, "construction_phase: %s end elapsed_ns=%lld\n",
                         m_label, elapsed(m_start));
            std::fflush(stderr);
            m_label = nullptr;
        }
    }

    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    const char* m_label;
    Clock::time_point m_start{};
};

// Per-call-site, per-thread cumulative totals; report at coarse intervals
// and at normal shutdown. No shared locks and no per-call log writes.
class Batch final
{
public:
    explicit Batch(const char* label) noexcept : m_label(label) {}
    ~Batch() noexcept
    {
        if (m_count && m_count % interval != 0 && m_count != 1)
            report();
    }

    void add(long long ns) noexcept
    {
        ++m_count;
        m_total += ns;
        if (m_count == 1 || m_count % interval == 0)
            report();
    }

private:
    void report() const noexcept
    {
        std::fprintf(stderr, "construction_batch: %s calls=%llu cumulative_ns=%lld\n",
                     m_label, m_count, m_total);
        std::fflush(stderr);
    }

    static constexpr unsigned long long interval = 5000;
    const char* m_label;
    unsigned long long m_count = 0;
    long long m_total = 0;
};

class Sample final
{
public:
    explicit Sample(Batch& batch) noexcept : m_batch(enabled() ? &batch : nullptr)
    {
        if (m_batch)
            m_start = Clock::now();
    }
    ~Sample() noexcept { finish(); }
    void finish() noexcept
    {
        if (m_batch) {
            m_batch->add(elapsed(m_start));
            m_batch = nullptr;
        }
    }

    Sample(const Sample&) = delete;
    Sample& operator=(const Sample&) = delete;

private:
    Batch* m_batch;
    Clock::time_point m_start{};
};
}

#define TONATIUHPP_CONSTRUCTION_SCOPE(variable, label) TonatiuhConstructionTiming::Scope variable(label)
#define TONATIUHPP_CONSTRUCTION_END(variable) variable.finish()
#define TONATIUHPP_CONSTRUCTION_BATCH(variable, label) \
    static thread_local TonatiuhConstructionTiming::Batch variable##Totals(label); \
    TonatiuhConstructionTiming::Sample variable(variable##Totals)
#else
#define TONATIUHPP_CONSTRUCTION_SCOPE(variable, label) ((void)0)
#define TONATIUHPP_CONSTRUCTION_END(variable) ((void)0)
#define TONATIUHPP_CONSTRUCTION_BATCH(variable, label) ((void)0)
#endif
