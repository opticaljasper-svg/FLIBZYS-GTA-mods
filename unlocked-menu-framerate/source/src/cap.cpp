#include "cap.h"

#include <algorithm>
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
// 0xF6D190 in the same one: the same work, but for the game's own cap
constexpr int kBack[] = {
    0x55, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8D, 0x6C, 0x24, 0x40, 0x48, 0xC7, 0x45, 0xF8, 0xFE, 0xFF, 0xFF, 0xFF, 0x89, 0xD6, 0x89, 0xCF,  // esi: fps, edi: there is one
    0xE8, -1, -1, -1, -1, 0x24, 0x01, 0x88, 0x45, 0xF7,
    0x44, 0x8B, 0x35, -1, -1, -1, -1, 0x48, 0x8B, 0x1D, -1, -1, -1, -1, 0x48, 0x8B, 0x05, -1, -1, -1, -1, 0x48, 0x89, 0x44, 0x24, 0x28, 0x89, 0x74, 0x24, 0x20,
    0x48, 0x8D, 0x0D, -1, -1, -1, -1, 0x31, 0xD2, 0x41, 0x89, 0xF9, 0xE8, -1, -1, -1, -1, 0x90,  // set(state, 0, -, there is one, fps)
    0x83, 0x3D, -1, -1, -1, -1, 0xFF,
};
constexpr size_t kBackInUse = 37, kBackState = 67;
static_assert(sizeof kBack / sizeof *kBack == 92 && kBytes[0] == kBack[0]);
static_assert(kBack[kBackInUse] == 0x44 && kBack[kBackInUse + 2] == 0x35 && kBack[kBackState] == 0x48 && kBack[kBackState + 2] == 0x0D);
int32_t far4(const uint8_t* at) {
    int32_t v;
    memcpy(&v, at, 4);
    return v;
}
static_assert(kBytes[kInUse] == 0x8B && kBytes[kInUse + 1] == 0x1D && kBytes[kState] == 0x48 && kBytes[kState + 2] == 0x0D);
}  // namespace

namespace {
template <size_t N>
bool sameBytes(const uint8_t* at, const int (&bytes)[N]) {
    size_t k = 0;
    while (k < N && (bytes[k] < 0 || at[k] == bytes[k])) k++;
    return k == N;
}
// The address an instruction points to, from the start of the code
size_t pointsTo(const uint8_t* code, size_t instruction, size_t length, size_t numberAt) {
    return instruction + length + static_cast<size_t>(static_cast<ptrdiff_t>(far4(code + instruction + numberAt)));
}
}  // namespace

bool search(const uint8_t* code, size_t size, Found& out) {
    int found = 0, foundBack = 0;
    size_t stateBack = 0;
    for (size_t i = 0; size >= kCount && i <= size - kCount; i++) {
        const void* next = memchr(code + i, kBytes[0], size - kCount - i + 1);
        if (!next) break;
        i = static_cast<size_t>(static_cast<const uint8_t*>(next) - code);
        if (sameBytes(code + i, kBytes)) {
            out.function = i, out.state = pointsTo(code, i + kState, 7, 3);
            // The other address is the state's +0x168: so it is laid out as known
            if (pointsTo(code, i + kInUse, 6, 2) != out.state + 0x168 || ++found > 1) return false;
        } else if (sameBytes(code + i, kBack)) {
            out.giveBack = i, stateBack = pointsTo(code, i + kBackState, 7, 3);
            if (pointsTo(code, i + kBackInUse, 7, 3) != stateBack + 0x168 || ++foundBack > 1) return false;
        }
    }
    return found == 1 && foundBack == 1 && stateBack == out.state;
}

namespace {
// mov TO, REGISTER (32 bits; LLVM's way of writing it). The register, or -1
int movedTo(const uint8_t* at, int to) {
    if ((at[0] != 0x41 && at[0] != 0x45) || at[1] != 0x89 || (at[2] & 0xC7) != (0xC0 | (to - 8))) return -1;  // TO: r8 or r9
    return ((at[2] >> 3) & 7) + (at[0] == 0x45 ? 8 : 0);
}
// Whether the function keeps its argument FROM (1: ecx, 2: edx) in KEPT, near its start
bool keeps(const uint8_t* code, size_t begin, size_t before, int from, int kept) {
    const uint8_t modrm = static_cast<uint8_t>(0xC0 | (from << 3) | (kept & 7));
    for (size_t i = begin; i + 3 <= before && i < begin + 64; i++)
        if (code[i] == 0x89 && code[i + 1] == modrm && (i > begin && code[i - 1] == 0x41) == (kept >= 8)) return true;
    return false;
}
// Whether something between the two points to TARGET
bool pointed(const uint8_t* code, size_t begin, size_t end, size_t target) {
    for (size_t i = begin; i + 4 <= end; i++)
        if (i + 4 + static_cast<size_t>(static_cast<ptrdiff_t>(far4(code + i))) == target) return true;
    return false;
}
struct Setter { size_t begin, state, call; };
// lea rcx, [state], and the other arguments in any order, and the call. 1: set(state, 1, fps, 0), 2: set(state, 0, -, there is one, fps), 0: neither
int setterAt(const uint8_t* code, size_t begin, size_t end, size_t lea, Setter& out) {
    size_t at = lea + 7;
    bool one = false, none = false, noFourth = false;
    int fps = -1, is = -1;
    for (int k = 0; k < 4 && at + 5 <= end; k++) {
        const uint8_t* const c = code + at;
        if (c[0] == 0xE8) {
            out = {begin, pointsTo(code, lea, 7, 3), pointsTo(code, at, 5, 1)};
            if (!pointed(code, begin, lea, out.state + 0x168)) return 0;  // so it is laid out as known
            if (one && noFourth && fps >= 0 && is < 0) return keeps(code, begin, lea, 1, fps) ? 1 : 0;
            if (!none || is < 0 || fps >= 0 || !keeps(code, begin, lea, 1, is)) return 0;
            for (size_t i = begin; i + 4 <= lea; i++)  // mov [rsp + 0x20], fps
                if (code[i] == 0x89 && (code[i + 1] & 0xC7) == 0x44 && code[i + 2] == 0x24 && code[i + 3] == 0x20 &&
                    keeps(code, begin, i, 2, ((code[i + 1] >> 3) & 7) + (i > begin && code[i - 1] == 0x44 ? 8 : 0))) return 2;
            return 0;
        }
        if (c[0] == 0xBA && far4(c + 1) == 1) one = true, at += 5;
        else if (c[0] == 0x31 && c[1] == 0xD2) none = true, at += 2;
        else if (c[0] == 0x45 && c[1] == 0x31 && c[2] == 0xC9) noFourth = true, at += 3;
        else if (movedTo(c, 8) >= 0) fps = movedTo(c, 8), at += 3;
        else if (movedTo(c, 9) >= 0) is = movedTo(c, 9), at += 3;
        else return 0;
    }
    return 0;
}
}  // namespace

bool searchByWork(const uint8_t* code, size_t size, const Function* functions, size_t count, Found& out) {
    constexpr size_t kMany = 16;
    Setter sets[kMany], backs[kMany];
    size_t nSets = 0, nBacks = 0;
    for (size_t f = 0; f < count; f++) {
        const size_t begin = functions[f].begin, end = functions[f].end;
        if (begin >= end || end > size || end - begin < 40) continue;
        const uint8_t first = code[begin];
        if (first != 0x41 && first != 0x48 && first != 0x89 && (first < 0x50 || first > 0x57)) continue;
        for (size_t i = begin; i + 12 <= end && i < begin + 200; i++) {
            if (code[i] != 0x48 || code[i + 1] != 0x8D || code[i + 2] != 0x0D) continue;
            Setter s;
            const int what = setterAt(code, begin, end, i, s);
            if (what && (what == 1 ? nSets : nBacks) == kMany) return false;
            if (what == 1) sets[nSets++] = s;
            if (what == 2) backs[nBacks++] = s;
        }
    }
    int pairs = 0;
    for (size_t a = 0; a < nSets; a++)
        for (size_t b = 0; b < nBacks; b++)
            if (sets[a].state == backs[b].state && sets[a].call == backs[b].call) out.function = sets[a].begin, out.giveBack = backs[b].begin, out.state = sets[a].state, pairs++;
    return pairs == 1;
}

// Darner itself (its native mode, source 49ed215): the compiler has put the question whether the game rests into the function, which makes it long. It ends with
// both answers side by side: 1 and 5, past the other one; or the number. The number it reads, or 0. FUNCTION ends at the first int 3 pair
size_t restsInside(const uint8_t* code, size_t size, size_t f) {
    constexpr size_t kMost = 0x600;
    constexpr int kEnd[] = {0xB8, 1, 0, 0, 0, 0xBA, 5, 0, 0, 0, 0xEB, 0x0D,                                // mov eax, 1; mov edx, 5; jmp over the next four
                            0x8B, 0x15, -1, -1, -1, -1, 0x31, 0xC0, 0x85, 0xD2, 0x0F, 0x95, 0xC0,          // mov edx, [most]; xor eax, eax; test edx, edx; setne al
                            0x48, -1, 0xC4};                                                               // add rsp, ...: and out
    constexpr size_t kLong = sizeof kEnd / sizeof *kEnd;
    size_t there = 0;
    for (size_t i = f; i + kLong <= size && i < f + kMost; i++) {
        if (code[i] == 0xCC && code[i + 1] == 0xCC) break;
        if (!sameBytes(code + i, kEnd)) continue;
        if (there) return 0;
        there = pointsTo(code, i + 12, 6, 2);
    }
    return there;
}

// The same question in Darner's family. The number it reads, or 0. Two shapes: a list of limits on the stack, or the number alone
size_t portMost(const uint8_t* code, size_t size, size_t f) {
    constexpr size_t kLength = 0x1C0;
    if (size - f < kLength) return 0;
    const uint8_t* p = code + f;
    constexpr int kFive[] = {0xB8, 1, 0, 0, 0, 0xBA, 5, 0, 0, 0};  // mov eax, 1; mov edx, 5: it rests
    size_t from = 0;
    for (size_t i = 0; i < 24 && !from; i++) {  // call; test al, al; je or jne
        if (p[i] != 0xE8 || p[i + 5] != 0x84 || p[i + 6] != 0xC0 || (p[i + 7] != 0x74 && p[i + 7] != 0x75)) continue;
        const size_t rests = p[i + 7] == 0x74 ? i + 9 : i + 9 + p[i + 8];
        if (rests + 10 > kLength || !sameBytes(p + rests, kFive)) return 0;
        from = p[i + 7] == 0x74 ? i + 9 + p[i + 8] : i + 9;
    }
    if (!from) return restsInside(code, size, f);
    for (size_t i = from; i <= from + 8 && i + 14 <= kLength; i++)
        if (p[i] == 0x8B && p[i + 1] == 0x15 && p[i + 6] == 0x31 && p[i + 7] == 0xC0 && p[i + 8] == 0x85 && p[i + 9] == 0xD2 && p[i + 10] == 0x0F && p[i + 11] == 0x95 && p[i + 12] == 0xC0) return pointsTo(code, f + i, 6, 2);
    for (size_t i = from; i + 4 <= kLength; i++) {
        if (p[i] != 0x89 || (p[i + 1] & 0xC7) != 0x44 || p[i + 2] != 0x24 || p[i + 3] != 0x3C || (p[i - 1] & 0xF0) == 0x40) continue;  // mov [rsp+3Ch], REGISTER
        const int reg = p[i + 1] >> 3 & 7;
        size_t there = 0;
        for (size_t k = from; k + 6 <= i; k++) {
            if (p[k] != 0x8B || p[k + 1] != (5 | reg << 3) || (p[k - 1] & 0xF0) == 0x40) continue;
            if (there) return 0;  // read twice: not as known
            there = pointsTo(code, f + k, 6, 2);
        }
        return there;
    }
    return 0;
}

bool searchNative(const uint8_t* code, size_t size, size_t& most, size_t* ask) {
    constexpr int kAsk[] = {0x8B, 0x15, -1, -1, -1, -1, 0x31, 0xC0, 0x85, 0xD2, 0x0F, 0x95, 0xC0, 0xC3};  // mov edx, [most]; xor eax, eax; test edx, edx; setne al; ret
    constexpr int kAsk2[] = {0x31, 0xC0, 0x8B, 0x15, -1, -1, -1, -1, 0x85, 0xD2, 0x0F, 0x95, 0xC0, 0xC3};
    constexpr size_t kLength = sizeof kAsk / sizeof *kAsk, kNear = 512;
    constexpr uint8_t kSixtieth[] = {0x78, 0x51, 0xFE, 0x00};  // 16667000 ns
    int found = 0;
    size_t last = 0;
    for (size_t at = 0; size >= 4 && at <= size - 4; at++) {
        const void* next = memchr(code + at, kSixtieth[0], size - 3 - at);
        if (!next) break;
        at = static_cast<size_t>(static_cast<const uint8_t*>(next) - code);
        if (memcmp(code + at, kSixtieth, 4)) continue;
        for (size_t i = std::max(last, at > kNear ? at - kNear : 0); i + 7 <= size && i < at + kNear; i++) {
            last = i + 1;  // each place once
            if ((code[i] != 0x48 && code[i] != 0x4C) || code[i + 1] != 0x8D || (code[i + 2] & 0xC7) != 0x05) continue;  // lea
            const size_t f = pointsTo(code, i, 7, 3);
            if (f >= size || size - f < kLength) continue;
            const size_t mov = sameBytes(code + f, kAsk) ? f : sameBytes(code + f, kAsk2) ? f + 2 : 0;
            const size_t there = mov ? pointsTo(code, mov, 6, 2) : portMost(code, size, f);
            if (!there) continue;
            if (found && there != most) return false;
            if (ask) *ask = found && f != *ask ? 0 : f;
            most = there, found = 1;
        }
    }
    return found && !(most & 3);
}

uint32_t rateOf(uint64_t s, uint32_t ns) {
    if (s > 1 || ns >= 1000000000) return 0;
    const uint64_t all = s * 1000000000 + ns;
    const uint64_t fps = all ? (1000000000 + all / 2) / all : 0;
    return fps <= 1000 ? static_cast<uint32_t>(fps) : 0;
}

bool sensible(const Cap& c) {
    if (c.mine > 1 || (c.mine && (c.fps < 1 || c.fps > 1000)) || c.s > 1 || c.ns >= 1000000000) return false;
    if (!c.mine) return c.own <= 1000;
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
    if (!menu) m_left = false, m_chosen = -1;
    if (!m_before && !(menu && wanted && !m_left)) return Nothing;
    if (!read(now) || (!m_before && !sensible(now))) {
        // Read while VODKA was writing it: once more next time
        if (++m_bad < 40) return Nothing;
        lastTry();
        return m_before = m_ours = 0, m_broken = true, Broken;
    }
    m_bad = 0;
    if (m_before) {
        // Only the number tells whose it is. The time doesn't: the game may have asked for its own meanwhile, and the cap has to go back all the same
        if (now.mine != 1 || now.fps != m_ours) return m_before = m_ours = 0, m_left = menu, TheirsNow;  // chosen in F10 meanwhile
        if (menu && wanted) return Nothing;
        const bool done = putBack();
        m_before = m_ours = 0;
        return done ? PutBack : (m_broken = true, Broken);
    }
    const int64_t chosen = now.mine ? now.fps : 0;
    if (m_chosen < 0) m_chosen = chosen;
    else if (m_chosen != chosen) return m_left = true, TheirsNow;  // chosen in F10 while nothing was raised
    const uint32_t up = target(refresh);
    const uint32_t from = now.mine ? now.fps : now.own;
    if (!from || from >= up) return Nothing;
    if (!set(up)) return m_broken = true, Broken;
    return m_own = !now.mine, m_before = from, m_ours = up, Raised;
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

bool sensiblePace(const Pace& p) {
    const auto fits = [](uint64_t s, uint32_t ns) { return s <= 1 && ns < 1000000000 && s * 1000000000 + ns >= 1000000; };
    return fits(p.askedS, p.askedNs) && fits(p.usedS, p.usedNs);
}
uint32_t oursFor(uint32_t fps) {
    if (fps < 60 || fps > 1000) return 0;
    const uint32_t ns = (1000000000 + fps / 2) / fps;
    return ns % 1000 ? ns : ns - 1;
}
void Asked::lift(uint32_t fps) {
    Pace p;
    if (!m_theirs) m_ours = oursFor(fps);  // the same one until it is back
    if (!m_ours || !read(p) || !sensiblePace(p) || p.askedS || p.askedNs <= m_ours) return;  // a whole second or more isn't a frame rate: left alone
    if (swap(p.askedNs, m_ours)) m_theirs = p.askedNs;
}
void Asked::back() {
    Pace p;
    if (!m_theirs || !read(p)) return;  // not readable just now: asked again at the next look
    if (p.askedNs == m_ours && !p.askedS && !swap(m_ours, m_theirs)) return;
    m_theirs = 0;  // or the game has asked anew: that stays
}

}  // namespace mf
