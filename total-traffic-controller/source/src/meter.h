// How long this mod holds the game up, for the log: a line after half a minute, then every five minutes.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cstdio>

class Meter {
public:
    struct Turn {  // from here to the end of its block
        explicit Turn(Meter& m) : meter(m) { QueryPerformanceCounter(&from); }
        ~Turn() { meter.add(from); }
        Turn(const Turn&) = delete;
        Turn& operator=(const Turn&) = delete;
        Meter& meter;
        LARGE_INTEGER from;
    };
    // TRUE: text has something for the log
    bool due(const char* what, char* text, size_t size) {
        const ULONGLONG now = GetTickCount64();
        if (!m_next) m_next = now + 30000;
        if (now < m_next || !m_turns || m_lines >= 12) return false;
        snprintf(text, size, "%s takes %.3f ms, %.2f at most, %d over 1 ms, over %d times", what, m_all / m_turns, m_most, m_long, m_turns);
        m_next = now + 300000, m_lines++, m_all = m_most = 0, m_turns = m_long = 0;
        return true;
    }

private:
    void add(const LARGE_INTEGER& from) {
        LARGE_INTEGER to, second;
        QueryPerformanceCounter(&to), QueryPerformanceFrequency(&second);
        const double ms = 1000.0 * static_cast<double>(to.QuadPart - from.QuadPart) / static_cast<double>(second.QuadPart);
        m_all += ms, m_most = std::max(m_most, ms), m_turns++, m_long += ms > 1;
    }
    double m_all = 0, m_most = 0;
    int m_turns = 0, m_long = 0, m_lines = 0;
    ULONGLONG m_next = 0;
};
