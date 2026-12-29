#include "cap.h"

#include <cstring>

namespace mf {
namespace {
// 0xF6CDA0 in VODKA Continued of 2026-12-27. -1: an address, another in each build
constexpr int kBytes[] = {
    0x55, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x6C, 0x24, 0x40, 0x48, 0xC7, 0x45, 0x00, 0xFE, 0xFF, 0xFF, 0xFF, 0x89, 0xCE,  // mov esi, ecx
    0xE8, -1, -1, -1, -1, 0x24, 0x01, 0x88, 0x45, 0xFF,                                                                                       // its lock
    0x8B, 0x1D, -1, -1, -1, -1, 0x48, 0x8B, 0x3D, -1, -1, -1, -1, 0x48, 0x8B, 0x05, -1, -1, -1, -1, 0x48, 0x89, 0x44, 0x24, 0x28,
    0x48, 0x8D, 0x0D, -1, -1, -1, -1, 0xBA, 0x01, 0x00, 0x00, 0x00, 0x41, 0x89, 0xF0, 0x45, 0x31, 0xC9, 0xE8, -1, -1, -1, -1, 0x90,           // set(state, 1, fps, 0)
    0x83, 0x3D, -1, -1, -1, -1, 0xFF,
};
constexpr size_t kCount = sizeof kBytes / sizeof *kBytes;
constexpr size_t kInUse = 33, kState = 58;  // where the two instructions with the addresses start
int32_t far4(const uint8_t* at) {
    int32_t v;
    memcpy(&v, at, 4);
    return v;
}
static_assert(kBytes[kInUse] == 0x8B && kBytes[kInUse + 1] == 0x1D && kBytes[kState] == 0x48 && kBytes[kState + 2] == 0x0D);
}  // namespace

bool search(const uint8_t* code, size_t size, Found& out) {
    int found = 0;
    for (size_t i = 0; size >= kCount && i <= size - kCount; i++) {
        const void* next = memchr(code + i, kBytes[0], size - kCount - i + 1);
        if (!next) break;
        i = static_cast<size_t>(static_cast<const uint8_t*>(next) - code);
        size_t k = 1;
        while (k < kCount && (kBytes[k] < 0 || code[i + k] == kBytes[k])) k++;
        if (k < kCount) continue;
        out.function = i;
        out.state = i + kState + 7 + static_cast<size_t>(static_cast<ptrdiff_t>(far4(code + i + kState + 3)));
        // The other address is the state's +0x168: so it is laid out as known
        const size_t inUse = i + kInUse + 6 + static_cast<size_t>(static_cast<ptrdiff_t>(far4(code + i + kInUse + 2)));
        if (inUse != out.state + 0x168) return false;
        if (++found > 1) return false;
    }
    return found == 1;
}

bool sensible(const Cap& c) {
    if (c.mine > 1 || (c.mine && (c.fps < 1 || c.fps > 1000)) || c.s > 1 || c.ns >= 1000000000) return false;
    if (!c.mine) return true;
    const uint64_t us = (1000000ull + c.fps / 2) / c.fps, now = c.s * 1000000 + c.ns / 1000;
    return now >= us - 1 && (now <= us + 1 || now <= 100000);
}

uint32_t target(uint32_t refresh) {
    uint32_t t = refresh < 60 ? 60 : refresh > 360 ? 360 : refresh;
    t++;
    while (t % 5 == 0 || t % 12 == 0) t++;
    return t;
}

Raiser::Event Raiser::step(bool menu, bool wanted, uint32_t refresh) {
    Cap now;
    if (m_broken) return Nothing;
    if (!menu) m_left = false;
    if (!m_before && !(menu && wanted && !m_left)) return Nothing;
    if (!read(now) || (!m_before && !sensible(now))) {
        // Read while VODKA was writing it: once more next time
        if (++m_bad < 40) return Nothing;
        if (m_before) set(m_before);
        return m_before = m_ours = 0, m_broken = true, Broken;
    }
    m_bad = 0;
    if (m_before) {
        // Only the number tells whose it is. The time doesn't: the game may have asked for its own meanwhile, and the cap has to go back all the same
        if (now.mine != 1 || now.fps != m_ours) return m_before = m_ours = 0, m_left = menu, TheirsNow;  // chosen in F10 meanwhile
        if (menu && wanted) return Nothing;
        const bool done = set(m_before);
        m_before = m_ours = 0;
        return done ? PutBack : (m_broken = true, Broken);
    }
    const uint32_t up = target(refresh);
    if (!now.mine || now.fps >= up) return Nothing;  // the game's own cap: there is no number to give back
    if (!set(up)) return m_broken = true, Broken;
    return m_before = now.fps, m_ours = up, Raised;
}

namespace {
bool aStep(float v) { return v >= 0.0009f && v <= 0.11f; }  // 1000 to 10 frames a second; not a NaN either
}
bool Clock::ready() const {
    float v = 0;
    return read(v) && aStep(v);
}
void Clock::raise(uint32_t fps) {
    float v = 0;
    if (m_ours > 0 || !fps || !read(v) || !aStep(v)) return;
    const float up = 1.0f / static_cast<float>(fps);
    if (v > up && write(up)) m_theirs = v, m_ours = up;
}
void Clock::keep() {
    float v = 0;
    if (m_ours <= 0 || !read(v) || v == m_ours || !aStep(v)) return;
    m_theirs = v;
    if (v > m_ours) write(m_ours);
}
void Clock::back(uint32_t fps) {
    float v = 0;
    if (m_ours <= 0) return;
    if (fps >= 10 && fps <= 1000) m_theirs = 1.0f / static_cast<float>(fps);
    if (!read(v)) return;  // still raised: asked again at the next look
    if (v == m_ours && !write(m_theirs)) return;
    m_ours = m_theirs = 0;
}

}  // namespace mf
