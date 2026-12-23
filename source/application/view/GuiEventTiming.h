#pragma once

// The normal GUI is built with neither the QApplication/SoQt subclasses nor
// any of the scope objects below. Diagnostic builds opt in at runtime too.
#ifdef TONATIUHPP_CONSTRUCTION_TIMING
#include "libraries/ConstructionTiming.h"
#include <array>
#include <cstddef>
#include <cstring>

namespace TonatiuhGuiEventTiming
{
using TonatiuhConstructionTiming::Clock;
using TonatiuhConstructionTiming::elapsed;

enum class Kind : std::size_t {
    Paint, Update, Expose, Timer, DeferredDelete, MetaCall, Layout,
    Polish, Geometry, Visibility, Child, Other, Count
};

inline constexpr const char* names[] = {
    "paint", "update", "expose", "timer", "deferred_delete", "meta_call",
    "layout", "polish", "geometry", "visibility", "child", "other"
};
static_assert(sizeof(names) / sizeof(*names) == static_cast<std::size_t>(Kind::Count));

struct Totals
{
    unsigned long long calls = 0;
    long long inclusive = 0;
    long long exclusive = 0;
    long long maximum = 0;
    int maxType = 0;
    char maxReceiver[96] = {};
};

class EventSample;
struct Capture
{
    std::array<Totals, static_cast<std::size_t>(Kind::Count)> events{};
    EventSample* current = nullptr;
    unsigned redrawDepth = 0;
    unsigned long long redrawCalls = 0;
    long long redrawTotal = 0;
    long long redrawFirst = 0;
    long long redrawMaximum = 0;
    long long redrawOutsideEvent = 0;
};

// Scope is intentionally limited to the thread executing the script's
// processEvents call. Other threads cannot contribute to these wall times.
inline thread_local Capture* active = nullptr;

class Window final
{
public:
    explicit Window(const char* label) noexcept
    {
        if (!TonatiuhConstructionTiming::enabled() || active)
            return; // Nested pumps are included in the outer capture.
        m_label = label;
        m_start = Clock::now();
        active = &m_capture;
    }
    ~Window() noexcept
    {
        if (!m_label) return;
        const long long wall = elapsed(m_start);
        active = nullptr;
        unsigned long long calls = 0;
        long long exclusive = 0;
        for (const Totals& event : m_capture.events) {
            calls += event.calls;
            exclusive += event.exclusive;
        }
        std::fprintf(stderr,
            "construction_event_window: %s elapsed_ns=%lld calls=%llu exclusive_ns=%lld\n",
            m_label, wall, calls, exclusive);
        for (std::size_t i = 0; i < m_capture.events.size(); ++i) {
            const Totals& event = m_capture.events[i];
            if (!event.calls) continue;
            std::fprintf(stderr,
                "construction_event: %s category=%s calls=%llu inclusive_ns=%lld exclusive_ns=%lld max_ns=%lld max_type=%d max_receiver=%s\n",
                m_label, names[i], event.calls, event.inclusive, event.exclusive,
                event.maximum, event.maxType, event.maxReceiver);
        }
        std::fprintf(stderr,
            "construction_redraw: %s calls=%llu cumulative_ns=%lld first_ns=%lld max_ns=%lld outside_event_ns=%lld\n",
            m_label, m_capture.redrawCalls, m_capture.redrawTotal,
            m_capture.redrawFirst, m_capture.redrawMaximum, m_capture.redrawOutsideEvent);
        std::fflush(stderr);
    }
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
private:
    Capture m_capture;
    const char* m_label = nullptr;
    Clock::time_point m_start{};
};

class EventSample final
{
public:
    EventSample(Kind kind, int type, const char* receiver) noexcept
        : m_capture(active), m_kind(kind), m_type(type)
    {
        if (!m_capture) return;
        m_parent = m_capture->current;
        m_capture->current = this;
        // A DeferredDelete event may destroy its receiver. Copy the name
        // before dispatch, and do not touch the QObject or QEvent afterward.
        std::snprintf(m_receiver, sizeof(m_receiver), "%s", receiver ? receiver : "unknown");
        m_start = Clock::now();
    }
    ~EventSample() noexcept
    {
        if (!m_capture) return;
        const long long duration = elapsed(m_start);
        m_capture->current = m_parent;
        if (m_parent) m_parent->m_nested += duration;
        Totals& totals = m_capture->events[static_cast<std::size_t>(m_kind)];
        ++totals.calls;
        totals.inclusive += duration;
        totals.exclusive += duration > m_nested ? duration - m_nested : 0;
        if (totals.calls == 1 || duration > totals.maximum) {
            totals.maximum = duration;
            totals.maxType = m_type;
            std::memcpy(totals.maxReceiver, m_receiver, sizeof(m_receiver));
        }
    }
    EventSample(const EventSample&) = delete;
    EventSample& operator=(const EventSample&) = delete;
private:
    Capture* m_capture;
    Kind m_kind;
    int m_type;
    EventSample* m_parent = nullptr;
    Clock::time_point m_start{};
    long long m_nested = 0;
    char m_receiver[96] = {};
};

class RedrawSample final
{
public:
    RedrawSample() noexcept : m_capture(active)
    {
        if (!m_capture) return;
        m_outer = m_capture->redrawDepth++ == 0;
        if (!m_outer) return;
        m_outsideEvent = m_capture->current == nullptr;
        m_start = Clock::now();
    }
    ~RedrawSample() noexcept
    {
        if (!m_capture) return;
        --m_capture->redrawDepth;
        if (!m_outer) return;
        const long long duration = elapsed(m_start);
        if (++m_capture->redrawCalls == 1) m_capture->redrawFirst = duration;
        m_capture->redrawTotal += duration;
        if (duration > m_capture->redrawMaximum) m_capture->redrawMaximum = duration;
        if (m_outsideEvent) m_capture->redrawOutsideEvent += duration;
    }
    RedrawSample(const RedrawSample&) = delete;
    RedrawSample& operator=(const RedrawSample&) = delete;
private:
    Capture* m_capture;
    Clock::time_point m_start{};
    bool m_outer = false;
    bool m_outsideEvent = false;
};
}
#define TONATIUHPP_GUI_EVENT_WINDOW(variable, label) TonatiuhGuiEventTiming::Window variable(label)
#else
#define TONATIUHPP_GUI_EVENT_WINDOW(variable, label) ((void)0)
#endif
