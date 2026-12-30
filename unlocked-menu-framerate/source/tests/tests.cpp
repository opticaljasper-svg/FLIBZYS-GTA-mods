// search() on a file given as argument (only read), and the raising and putting back against a pretend cap
#include "../src/cap.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <vector>

using namespace mf;
static int g_checks = 0, g_failed = 0;
#define CHECK(x) (g_checks++, (x) ? void() : (g_failed++, void(printf("FAIL line %d: %s\n", __LINE__, #x))))

constexpr size_t kBackStateNumber = 70;  // the address of the state in the second function
static Cap g_cap;
static int g_sets = 0;
static bool g_readable = true, g_works = true;
static void choose(uint32_t fps) { g_cap = {1, fps, 0, (1000000 + fps / 2) / fps * 1000}; }
static void gameAsks() { if (g_cap.ns < 33333000) g_cap.ns = 33333000; }  // for 1/30 s: the longer one counts
static bool read(Cap& c) { return c = g_cap, g_readable; }
static int g_given = 0;
static bool giveBack(uint32_t fps) { return g_given++, g_works ? choose(fps), g_cap.mine = 0, g_cap.fps = 0, g_cap.own = fps, true : false; }
static bool set(uint32_t fps) { return g_sets++, g_works ? choose(fps), true : false; }
static float g_step = 0;
static bool g_stepThere = true;
static bool readStep(float& v) { return v = g_step, g_stepThere; }
static bool writeStep(float v) { return g_step = v, true; }
static Raiser fresh(uint32_t fps) {
    choose(fps), g_sets = 0, g_readable = g_works = true;
    Raiser r;
    r.read = read, r.set = set, r.giveBack = giveBack;
    return r;
}

int main(int argc, char** argv) {
    for (uint32_t hz : {0u, 30u, 59u, 60u, 75u, 119u, 120u, 144u, 165u, 240u, 360u, 1000u}) {
        const uint32_t t = target(hz);
        CHECK(t > 60 && t <= 370 && t % 5 && t % 12 && (hz < 60 || hz > 360 || (t > hz && t < hz + 6)));
    }
    {   // Opened, held, closed
        Raiser r = fresh(30);
        CHECK(r.step(false, true, 120) == Raiser::Nothing && !g_sets);
        CHECK(r.step(true, true, 120) == Raiser::Raised && g_cap.fps == 121 && r.before() == 30);
        int other = 0;
        for (int i = 0; i < 100; i++) other += r.step(true, true, 120) != Raiser::Nothing;
        CHECK(!other && g_sets == 1);
        CHECK(r.step(false, true, 120) == Raiser::PutBack && g_cap.fps == 30 && !r.before() && g_sets == 2);
        CHECK(r.step(true, true, 120) == Raiser::Raised && r.step(true, false, 120) == Raiser::PutBack && g_cap.fps == 30);  // switched off in the menu
        CHECK(r.step(true, true, 120) == Raiser::Raised && r.step(false, false, 120) == Raiser::PutBack && g_cap.fps == 30);  // unloaded
    }
    for (uint32_t chosen : {20u, 25u, 30u, 60u, 120u, 144u}) {  // another cap chosen in F10 while the menu is open, also the one from before
        Raiser r = fresh(30);
        r.step(true, true, 120), choose(chosen), g_sets = 0;
        CHECK(r.step(true, true, 120) == Raiser::TheirsNow);
        for (int i = 0; i < 5; i++) r.step(true, true, 120);
        r.step(false, true, 120);
        CHECK(g_cap.fps == chosen && !g_sets);
        r.step(true, true, 120), r.step(false, true, 120);
        CHECK(g_cap.fps == chosen);
    }
    {   // Chosen in the same moment as the menu closes; set to "default" in F10
        Raiser r = fresh(30);
        r.step(true, true, 120), choose(60);
        CHECK(r.step(false, true, 120) == Raiser::TheirsNow && g_cap.fps == 60);
        r = fresh(30), r.step(true, true, 120), g_cap = {0, 0, 0, 33333000};
        CHECK(r.step(false, true, 120) == Raiser::TheirsNow && g_cap.mine == 0 && g_sets == 1);
        CHECK(r.step(true, true, 120) == Raiser::Nothing && g_sets == 1);  // no number to give back
    }
    for (int after : {0, 1, 39, 40, 200}) {  // the game asks for its own time while it is raised (a save loaded from the menu): back all the same
        for (const bool off : {false, true}) {
            Raiser r = fresh(30);
            r.step(true, true, 120), gameAsks();
            int other = 0;
            for (int i = 0; i < after; i++) other += r.step(true, true, 120) != Raiser::Nothing;
            CHECK(!other && r.before() == 30);
            CHECK(r.step(off, !off, 120) == Raiser::PutBack && g_cap.fps == 30 && !r.broken());
            CHECK(r.step(true, true, 120) == Raiser::Raised);
        }
    }
    {   // The game holds a longer time than the cap from the start
        Raiser r = fresh(60);
        gameAsks();
        CHECK(r.step(true, true, 120) == Raiser::Raised && r.step(false, true, 120) == Raiser::PutBack && g_cap.fps == 60);
    }
    for (const uint32_t own : {30u, 60u}) {  // "default" in F10: the game's own cap goes up, and the game's own comes back
        Raiser r = fresh(own);
        giveBack(own), g_given = 0;
        const Cap was = g_cap;
        CHECK(r.step(true, true, 120) == Raiser::Raised && g_cap.mine == 1 && g_cap.fps == 121 && r.before() == own && g_sets == 1);
        CHECK(r.step(true, true, 120) == Raiser::Nothing);
        CHECK(r.step(false, true, 120) == Raiser::PutBack && g_given == 1 && g_sets == 1 && !g_cap.mine && !g_cap.fps && g_cap.own == own && g_cap.ns == was.ns);
        r.step(true, true, 120), choose(60);  // then one of the player's own
        CHECK(r.step(false, true, 120) == Raiser::TheirsNow && g_cap.mine == 1 && g_cap.fps == 60 && g_given == 1);
        CHECK(r.step(true, true, 120) == Raiser::Raised && r.step(false, true, 120) == Raiser::PutBack && g_cap.mine == 1 && g_cap.fps == 60 && g_given == 1);
        giveBack(own), g_given = 0, r.step(true, true, 120), g_readable = false;  // never readable again
        for (int i = 0; i < 50; i++) r.step(true, true, 120);
        CHECK(r.broken() && g_given == 1 && !g_cap.mine && g_cap.own == own);
    }
    CHECK(rateOf(0, 33333000) == 30 && rateOf(0, 16667000) == 60 && rateOf(0, 6944000) == 144 && rateOf(1, 0) == 1 && !rateOf(0, 0) && !rateOf(0, 0xFFFFFFFF) && !rateOf(5, 0) && !rateOf(0, 5));
    {   // Already high enough
        Raiser r = fresh(240);
        CHECK(r.step(true, true, 120) == Raiser::Nothing && !g_sets);
    }
    {   // Not readable for a moment, then for good; it doesn't work
        Raiser r = fresh(30);
        r.step(true, true, 120), g_readable = false;
        for (int i = 0; i < 10; i++) CHECK(r.step(false, true, 120) == Raiser::Nothing);
        g_readable = true;
        CHECK(r.step(false, true, 120) == Raiser::PutBack && g_cap.fps == 30);
        g_cap.ns = 5;  // the time doesn't go with the number: not the place it should be
        int broken = 0;
        for (int i = 0; i < 100; i++) broken += r.step(true, true, 120) == Raiser::Broken;
        CHECK(broken == 1 && r.broken() && g_sets == 2);
        r = fresh(30), r.step(true, true, 120), g_readable = false;  // never readable again while raised: put back all the same
        for (int i = 0; i < 50; i++) r.step(true, true, 120);
        CHECK(r.broken() && g_cap.fps == 30 && g_sets == 2);
        r = fresh(30), g_works = false;
        CHECK(r.step(true, true, 120) == Raiser::Broken && r.step(true, true, 120) == Raiser::Nothing && g_sets == 1);
    }
    {   // The game's clock: down with the cap, and back
        const float slow = 1 / 30.0f, fast = 1 / 146.0f;
        const auto clock = [&](float v) { Clock c; return c.read = readStep, c.write = writeStep, g_step = v, g_stepThere = true, c; };
        Clock c = clock(slow);
        c.back(), c.keep();
        CHECK(c.ready() && !c.raised() && g_step == slow);
        c.raise(146);
        CHECK(c.raised() && g_step == fast && c.ready());
        c.raise(200), c.keep();
        CHECK(g_step == fast);
        c.back(), c.back();
        CHECK(!c.raised() && g_step == slow);
        c.raise(146), g_step = 1 / 60.0f, c.keep();  // a setting changed in the menu: the game writes its own again
        CHECK(g_step == fast);
        c.back();
        CHECK(g_step == 1 / 60.0f);
        c = clock(slow), c.raise(146), c.back(60);  // chosen in F10: its number isn't there yet, or is
        CHECK(g_step == 1 / 60.0f);
        c = clock(slow), c.raise(146), g_step = 1 / 120.0f, c.back(60);
        CHECK(g_step == 1 / 120.0f);
        c = clock(1 / 240.0f), c.raise(146), c.keep(), c.back();  // already shorter
        CHECK(!c.raised() && g_step == 1 / 240.0f);
        for (const float odd : {0.0f, -1.0f, 5.0f, std::nanf("")}) {
            c = clock(odd), c.raise(146), c.back();
            CHECK(!c.ready() && !c.raised() && !memcmp(&g_step, &odd, 4));
        }
        for (const uint32_t fps : {0u, 60u}) {  // not readable just as the menu closes: back at the next look
            c = clock(slow), c.raise(146), g_stepThere = false, c.back(fps);
            CHECK(c.raised() && g_step == fast);
            g_stepThere = true, c.back();
            CHECK(!c.raised() && g_step == (fps ? 1 / 60.0f : slow));
        }
        c = clock(slow), g_stepThere = false, c.raise(146);
        CHECK(!c.ready() && g_step == slow);
    }
    CHECK(sensible({1, 30, 0, 33333000}) && sensible({1, 144, 0, 6944000}) && sensible({1, 60, 0, 33333000}) && !sensible({1, 30, 0, 16667000}) && !sensible({1, 60, 0, 900000000}) && !sensible({2, 30, 0, 33333000}) && !sensible({1, 0, 0, 0}));
    {  // the two functions as another compiler might write them: other registers, sizes and order
        std::vector<uint8_t> v;
        const auto add = [&](std::initializer_list<int> b) { for (const int x : b) v.push_back(static_cast<uint8_t>(x)); };
        const auto to = [&](std::initializer_list<int> op, int target) {  // an instruction that points there
            add(op);
            const int32_t d = target - static_cast<int>(v.size()) - 4;
            for (int i = 0; i < 4; i++) v.push_back(static_cast<uint8_t>(d >> (8 * i)));
        };
        struct Odd { int state = 0x5000, words = 0x5168, call = 0x900, kept = 0xCE; bool twice = false; };
        const auto make = [&](const Odd& o, std::vector<Function>& all) {
            v.clear(), all.clear();
            const auto fn = [&](auto body) { while (v.size() % 16) v.push_back(0xCC); const auto b = static_cast<uint32_t>(v.size()); body(); while (v.size() < b + 60) v.push_back(0x90); all.push_back({b, static_cast<uint32_t>(v.size())}); };
            fn([&] { add({0x53, 0x90, 0xC3}); });
            for (int k = 0; k < (o.twice ? 2 : 1); k++)
                fn([&] { add({0x41, 0x56, 0x48, 0x83, 0xEC, 0x58, 0x41, 0x89, o.kept}), to({0x8B, 0x3D}, 0x5168), to({0x48, 0x8D, 0x0D}, 0x5000), add({0x45, 0x31, 0xC9, 0x45, 0x89, 0xF0, 0xBA, 1, 0, 0, 0}), to({0xE8}, 0x900); });
            fn([&] { add({0x55, 0x48, 0x83, 0xEC, 0x60, 0x89, 0xCB, 0x41, 0x89, 0xD7}), to({0x8B, 0x3D}, o.words), add({0x44, 0x89, 0x7C, 0x24, 0x20}), to({0x48, 0x8D, 0x0D}, o.state), add({0x41, 0x89, 0xD9, 0x31, 0xD2}), to({0xE8}, o.call); });
            v.resize(0x1000);
        };
        std::vector<Function> all;
        Found f;
        const auto finds = [&](const Odd& o) { return make(o, all), searchByWork(v.data(), v.size(), all.data(), all.size(), f); };
        Odd good;
        good.kept = 0xCE;  // mov r14d, ecx
        make(good, all);
        CHECK(v[all[1].begin + 6] == 0x41 && v[all[1].begin + 8] == 0xCE);
        CHECK(searchByWork(v.data(), v.size(), all.data(), all.size(), f) && f.function == all[1].begin && f.giveBack == all[2].begin && f.state == 0x5000);
        CHECK(!search(v.data(), v.size(), f) && !searchByWork(v.data(), v.size(), all.data(), 2, f) && !searchByWork(v.data(), v.size(), nullptr, 0, f));
        Odd o = good; o.kept = 0xD6; CHECK(!finds(o));  // edx is kept, not ecx
        o = good, o.words = 0x5170, CHECK(!finds(o));   // laid out in another way
        o = good, o.state = 0x5010, o.words = 0x5178, CHECK(!finds(o));  // another state
        o = good, o.call = 0xA00, CHECK(!finds(o));
        o = good, o.twice = true, CHECK(!finds(o));
        make(good, all), all.push_back({0xFF0, 0x2000}), all.push_back({9, 3});  // ends outside, or before it starts
        CHECK(searchByWork(v.data(), v.size(), all.data(), all.size(), f));
    }
    {  // Native: the number behind the small function that the frame clock is given
        std::vector<uint8_t> v(0x3000, 0xCC);
        const auto put = [&](size_t at, std::initializer_list<int> b) { for (const int x : b) v[at++] = static_cast<uint8_t>(x); };
        const auto far = [&](size_t at, size_t target) { const auto d = static_cast<int32_t>(target - at - 4); memcpy(&v[at], &d, 4); };
        const uint32_t sixtieth = 16667000;
        put(0x200, {0x8B, 0x15, 0, 0, 0, 0, 0x31, 0xC0, 0x85, 0xD2, 0x0F, 0x95, 0xC0, 0xC3}), far(0x202, 0x5000);
        put(0x300, {0x31, 0xC0, 0x8B, 0x15, 0, 0, 0, 0, 0x85, 0xD2, 0x0F, 0x95, 0xC0, 0xC3}), far(0x304, 0x5010);
        size_t most = 0;
        CHECK(!searchNative(v.data(), v.size(), most));  // nobody is given it
        put(0x1000, {0x48, 0x8D, 0x05}), far(0x1003, 0x200);
        CHECK(!searchNative(v.data(), v.size(), most));  // no length of a frame near it
        memcpy(&v[0x1080], &sixtieth, 4), memcpy(&v[0x10A0], &sixtieth, 4);
        CHECK(searchNative(v.data(), v.size(), most) && most == 0x5000);
        put(0x1010, {0x4C, 0x8D, 0x3D}), far(0x1013, 0x300);
        CHECK(!searchNative(v.data(), v.size(), most));  // two of them: not used
        far(0x1003, 0x300);
        CHECK(searchNative(v.data(), v.size(), most) && most == 0x5010);  // the same one twice is one
        far(0x304, 0x5011), CHECK(!searchNative(v.data(), v.size(), most));
        far(0x1003, 0x2FFF), far(0x1013, 0x7FFF0000), CHECK(!searchNative(v.data(), v.size(), most) && !searchNative(v.data(), 3, most) && !searchNative(v.data(), 0, most));
    }
    if (argc > 2) {  // the first is VODKA's Native library
        std::ifstream file(argv[1], std::ios::binary);
        std::vector<uint8_t> d((std::istreambuf_iterator<char>(file)), {});
        CHECK(d.size() > 0x1000);
        if (d.size() > 0x1000) {
            uint32_t pe = 0, size = 0, raw = 0;
            memcpy(&pe, &d[0x3C], 4);
            const uint8_t* s = &d[pe + 24 + (d[pe + 20] | d[pe + 21] << 8)];
            memcpy(&size, s + 16, 4), memcpy(&raw, s + 20, 4);
            size_t most = 0;
            const bool found = searchNative(&d[raw], size, most);
            printf("Native: %s, the number at +0x%zX\n", found ? "found once" : "NOT found", most + 0x1000);
            CHECK(found);
        }
    }
    for (int a = argc > 2 ? 2 : 1; a < argc; a++) {  // VODKA's program files, never changed
        std::ifstream file(argv[a], std::ios::binary);
        std::vector<uint8_t> d((std::istreambuf_iterator<char>(file)), {});
        uint32_t pe = 0, size = 0, raw = 0;
        CHECK(d.size() > 0x1000);
        if (d.size() > 0x1000) {
            memcpy(&pe, &d[0x3C], 4);
            const uint8_t* s = &d[pe + 24 + (d[pe + 20] | d[pe + 21] << 8)];  // .text is the first
            memcpy(&size, s + 16, 4), memcpy(&raw, s + 20, 4);
            Found f;
            const bool found = search(&d[raw], size, f);
            printf("VODKA: %s, function +0x%zX, state +0x%zX\n", found ? "found once" : "NOT found", f.function + 0x1000, f.state + 0x1000);
            CHECK(found);
            size_t most = 0;
            CHECK(!searchNative(&d[raw], size, most));
            uint32_t list = 0, length = 0;  // the list of functions, brought from its place in memory to the one in the file
            memcpy(&list, &d[pe + 24 + 112 + 24], 4), memcpy(&length, &d[pe + 24 + 112 + 28], 4);
            std::vector<Function> all;
            for (int k = 0; k < (d[pe + 6] | d[pe + 7] << 8); k++) {
                uint32_t where[4];
                memcpy(where, s + 40 * k + 8, 16);
                if (list < where[1] || list >= where[1] + where[2]) continue;
                for (uint32_t i = 0; i + 12 <= length; i += 12) {
                    Function one;
                    memcpy(&one, &d[where[3] + (list - where[1]) + i], 8);
                    if (one.begin >= 0x1000) all.push_back({one.begin - 0x1000, one.end - 0x1000});
                }
            }
            Found w;
            const bool byWork = searchByWork(&d[raw], size, all.data(), all.size(), w);
            printf("  by its work: %s among %zu functions\n", byWork ? "found once" : "NOT found", all.size());
            CHECK(byWork && w.function == f.function && w.state == f.state && w.giveBack == f.giveBack);
            std::vector<uint8_t> two(&d[raw + f.function], &d[raw + f.function] + 0x500);
            Found g;
            CHECK(search(two.data(), two.size(), g));
            two.insert(two.end(), two.begin(), two.end());
            CHECK(!search(two.data(), two.size(), g));  // twice: not used
            two.resize(0x500);
            CHECK(!search(two.data(), 200, g));  // only the first of the two functions
            for (const size_t at : {size_t{30}, f.giveBack - f.function + 25, f.giveBack - f.function + kBackStateNumber}) {
                two[at] ^= 1;
                CHECK(!search(two.data(), two.size(), g));
                two[at] ^= 1;
            }
            CHECK(search(two.data(), two.size(), g) && !search(two.data(), 10, g));
        }
    }
    printf("%s: %d checks, %d failed\n", g_failed ? "FAIL" : "PASS", g_checks, g_failed);
    return g_failed != 0;
}
