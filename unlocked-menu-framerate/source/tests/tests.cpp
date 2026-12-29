// search() on a file given as argument (only read), and the raising and putting back against a pretend cap
#include "../src/cap.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

using namespace mf;
static int g_checks = 0, g_failed = 0;
#define CHECK(x) (g_checks++, (x) ? void() : (g_failed++, void(printf("FAIL line %d: %s\n", __LINE__, #x))))

static Cap g_cap;
static int g_sets = 0;
static bool g_readable = true, g_works = true;
static void choose(uint32_t fps) { g_cap = {1, fps, 0, (1000000 + fps / 2) / fps * 1000}; }
static void gameAsks() { if (g_cap.ns < 33333000) g_cap.ns = 33333000; }  // for 1/30 s: the longer one counts
static bool read(Cap& c) { return c = g_cap, g_readable; }
static bool set(uint32_t fps) { return g_sets++, g_works ? choose(fps), true : false; }
static float g_step = 0;
static bool g_stepThere = true;
static bool readStep(float& v) { return v = g_step, g_stepThere; }
static bool writeStep(float v) { return g_step = v, true; }
static Raiser fresh(uint32_t fps) {
    choose(fps), g_sets = 0, g_readable = g_works = true;
    Raiser r;
    r.read = read, r.set = set;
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
    if (argc > 1) {  // VODKA's program file, never changed
        std::ifstream file(argv[1], std::ios::binary);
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
            CHECK(found && f.function + 0x1000 == 0xF6CDA0 && f.state + 0x1000 == 0x1EC78C8);
            std::vector<uint8_t> two(&d[raw + f.function], &d[raw + f.function] + 200);
            Found g;
            CHECK(search(two.data(), two.size(), g));
            two.insert(two.end(), two.begin(), two.end());
            CHECK(!search(two.data(), two.size(), g));  // twice: not used
            two.resize(200), two[30] ^= 1;
            CHECK(!search(two.data(), two.size(), g) && !search(two.data(), 10, g));
        }
    }
    printf("%s: %d checks, %d failed\n", g_failed ? "FAIL" : "PASS", g_checks, g_failed);
    return g_failed != 0;
}
