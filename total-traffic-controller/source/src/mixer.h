// Puts models into the lists the game's traffic picks from, in place of some that are there, and puts those back. No game calls.
// The game then makes, drives and removes them as any other. Nothing of it is in the save or on the disk.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>

#include <vector>

#include "brain.h"
#include "groups.h"

namespace vt {

// Tractors, golf carts, diggers and the like. The mod's among them come only in their own areas, and rarely; the others never.
constexpr uint64_t kSlow[] = {
    0xF5CCDB992CA0BFD0ull, 0xDB4399E43A1C19DEull, 0x7859CDC26928CE2Dull, 0xB961DE72C18EDF77ull,
    0xF93024C990FA5BEEull, 0xC5D7B9CD1CA9D5DEull, 0x14A504B2366C4081ull, 0x1E24E10BAA8F013Aull,
    0xEF09B242B682B9A9ull, 0xB59FFDA014CF5C1Aull, 0xF3482F1C2BBA4F6Full, 0x61E7A0A5901B7F5Cull,
    0x87B4C6DC5B0F23AEull, 0x93081C85322F5E40ull, 0xE335F1738A073FEBull, 0x384976E3228FB145ull,
};
constexpr bool slow(uint64_t key) {
    for (const uint64_t k : kSlow)
        if (k == key) return true;
    return false;
}

// Monster trucks, buggies, quads, the airport's buses and shuttles. These and the slow ones stay where the game has them, whatever the settings: they aren't
// kept off the road nor changed for others, and none is added anywhere else.
constexpr uint64_t kPlaced[] = {
    0xEEBAE6AD3830E800ull, 0xAE4C6DB4025AB2FEull, 0xFDA9BEA1D416F987ull, 0xF72D33977C9E3BBBull, 0x10B562DEC1E138AAull,
    0x218ED6596DF2B209ull, 0x047F7E807B407545ull, 0x1064EA864C37F874ull, 0x4B82320CC5293143ull, 0x37BBC46694970469ull,
    0x8FDCF2BD589C7CA0ull, 0xC38702A78B32861Bull,
};
constexpr bool special(uint64_t key) {
    for (const uint64_t k : kPlaced)
        if (k == key) return true;
    return slow(key);
}

// How often each of the mod's comes against the others, as the author wants it (2026-12-25): "way more likely to spawn the more normal looking cars as
// opposed to the rare/unique cars"; the Kit Car about as rare as the game's own '64 Coquette, the Mamba a bit more than that. All others: 1.
struct Often { uint64_t key; double weight; };
constexpr Often kOften[] = {
    {0x78BDE0055076A5DEull, 1.4}, {0xB0BE6E84D970FC62ull, 1.4}, {0xEBFC100021CE01E2ull, 1.4},  // woodland, parkland, lasso: 3 was "too much" (2026-12-27; see kPlain)
    {0x72439F02BA1A9AC3ull, .8}, {0x1798B68C10F9C5D6ull, 1.4},                                                     // transgressor (the Sirius: "more rare not insanely rare", 2026-12-27; see kSirius), riata (in the city a lot less: kRiataInCity)
    {0x4956E53AFB9AE09Aull, .35},                                                                                    // sentinelclassic2: "almost good" at 1.2, "same issue" at .65
    {0x17CBD2686317A450ull, .3},                                                                                     // taco: "a bit too much" at .6
    // From here on rare ones (see rare): never a second one while one is around
    {0x65A46D35B8A9CFADull, .45}, {0xA6476A758597B199ull, .45},                                                      // ganado, deviant: about as rare as the '69 Gauntlet
    {0xE5735C4129014981ull, .2}, {0xD15B07BA93B816BDull, .2}, {0xD13C87879EDBAE35ull, .2},                         // stanier55, hermes, cometretro: rarer than the Patriot, and only where the rich are (see forTheRich)
    {0x98616824B640027Aull, .45}, {0x2334AD44ED971FF4ull, .45},                                                    // thrax, schutzen
    {0xA7F6AF9F0637077Cull, .12}, {0x4F973E5E23201EB3ull, .3},                                                       // cheetah2 ("too much in rich areas", 2026-12-27; see kCheetah), patriot3
    {0xFD9FB6022CD2E727ull, .25}, {0x7BC49229355A3150ull, .12}, {0x4D7D198C1208432Dull, .07},                        // riataclassic, mambagt, wymankitcar
};
// Only five of the mod's cars are ordinary ones, so with Additional above Normal those few made up all that came on top: three of the same at one light (the author,
// 2026-12-27). So the higher it is, the more these come too, up to so often. SPREAD: how far, 0 up to Normal, 1 from 160 on (see Plan). The Patriot, those for
// the rich, the '95 Cheetah, the '70 Riata, the Mamba and the Kit Car stay as rare as they are.
constexpr Often kSpread[] = {
    {0x65A46D35B8A9CFADull, 1.5}, {0xA6476A758597B199ull, 1.5}, {0x1798B68C10F9C5D6ull, 1.8},                                // ganado, deviant, riata
    {0x4956E53AFB9AE09Aull, .75}, {0x17CBD2686317A450ull, .75},                                                              // sentinelclassic2, taco
    {0x98616824B640027Aull, .9}, {0x2334AD44ED971FF4ull, .9},                                                                // thrax, schutzen
    {0x78BDE0055076A5DEull, 1.2}, {0xB0BE6E84D970FC62ull, 1.2}, {0xEBFC100021CE01E2ull, 1.2},                              // and these less: woodland, parkland, lasso
};
constexpr double often(uint64_t key, double spread) {
    double usual = 1;
    for (const Often& o : kOften)
        if (o.key == key) usual = o.weight;
    for (const Often& o : kSpread)
        if (o.key == key) return usual + spread * (o.weight - usual);
    return usual;
}

// Woodland, Parkland, Lasso, '85 Sentinel and Taco Van: "they can have more than 2 but it should be pretty rare" (2026-12-27). None more are sent
// for a while once there are more than three around; those already on their way still come. Held back from two on, as the Sirius, others came in floods.
constexpr uint64_t kPlain[] = {0x78BDE0055076A5DEull, 0xB0BE6E84D970FC62ull, 0xEBFC100021CE01E2ull, 0x4956E53AFB9AE09Aull, 0x17CBD2686317A450ull};
constexpr double kPlainFrom = 3.5, kPlainPer = 16, kPlainSpread = 1.3;  // so many are fine; on a busy road one in so many; more the higher Additional is
constexpr uint64_t kPlainRest = 30000;
// The '85 Sentinel and the Taco Van were at some 2% each before, the other three at 7%: against those alone the limit let them come twice as often
constexpr double kFewer = .3;
constexpr uint64_t kFewerRest = 100000;
constexpr bool fewer(uint64_t key) { return key == 0x4956E53AFB9AE09Aull || key == 0x17CBD2686317A450ull; }
constexpr bool plain(uint64_t key) {
    for (const uint64_t k : kPlain)
        if (k == key) return true;
    return false;
}
constexpr bool rare(uint64_t key, double spread) { return !plain(key) && often(key, spread) < .5; }
// The '50s Albany, the '55 Stanier and the '88 Comet: "almost exclusively in wealthy areas" (2026-12-25). How well they fit each neighborhood, of 100.
constexpr bool forTheRich(uint64_t key) { return key == 0xE5735C4129014981ull || key == 0xD15B07BA93B816BDull || key == 0xD13C87879EDBAE35ull; }
constexpr int kRichFit[Hoods] = {10, 100, 8, 15, 4, 1, 1, 1, 5};  // any rich center beach suburb poor industry country coast
// Rare, but anywhere alike
constexpr bool anywhereAlike(uint64_t key) { return key == 0x65A46D35B8A9CFADull || key == 0xA6476A758597B199ull; }  // ganado, deviant
// The modern Riata: "a bit lower outside Vice City proper and a lot lower in it"
constexpr uint64_t kRiata = 0x1798B68C10F9C5D6ull;
constexpr double kRiataInCity = .25;
constexpr uint64_t kCheetah = 0xA7F6AF9F0637077Cull;  // the '95 one: the game has it in lists of its own for the rich too, so what holds it back there is a long rest
constexpr uint64_t kSirius = 0x72439F02BA1A9AC3ull;  // "i shouldnt see three at the same stop": none more while two are around

// Buses that take passengers or serve the airport: with nothing but Patriots on those still run (2026-12-25), the vans don't.
constexpr uint64_t kBuses[] = {0x684A6B97B6B0AC27ull, 0x49BCB0CD2D5CEE43ull, 0xEEBAE6AD3830E800ull, 0x8FDCF2BD589C7CA0ull};  // bus2, coach, airbus, rentalbus
constexpr bool bus(uint64_t key) {
    for (const uint64_t k : kBuses)
        if (k == key) return true;
    return false;
}

// Dump trucks, cement mixers and the like. The game has them where it wants; the mod puts none in the city.
constexpr uint64_t kBuilders[] = {0xDDEF8843112B2F92ull, 0x449A8943A9DA8B26ull, 0xA8E5B3B75595F855ull, 0x81641535832FBD74ull};

// What the lists are to become, all parts from 0 to 1. The settings go as far as the player wants: nothing is held back to look usual.
struct Plan {
    double slider[Rows] = {};  // how far the slider of a kind has the say over the neighborhood, up to 1
    double anywhere = 0;       // the same, for the mod's put in
    double want[Rows] = {};   // for a kind above Normal: so much of everything becomes that kind
    double gone[Rows] = {};   // so much of a kind makes room, for those of
    double fill[Rows] = {};   // these kinds: the weight of each
    double extra = 0;         // so much becomes one of the mod's, whatever its kind
    double spread = 0;        // how much of it is to come of the mod's rarer ones too (see kSpread)
    bool usable[Rows] = {};   // the kinds whose vehicles of the mod may come
    double boost = 0;         // so much more or less than EXTRA is put in, as the roads have too few of the mod's or too many (see Streets)
    bool patriots = false;    // the TEST tab's switch: everything becomes a civilian Patriot, but for the buses
    bool only = false;        // nothing but the mod's
    bool wild = false;        // the mod's in the place of any kind
    bool gentle = false;      // no more of them than Normal: lists of one model in many looks (taxis) and the short ones of work vehicles stay
    bool filled = false;      // the lists see to how much there is of each kind: only those that are off are kept off the road, none by the clock
    bool on = false;          // or the lists stay the game's own
};
constexpr double kMostWanted = .95;
// How much of the traffic is the mod's cars (2026-12-25): "normal should be like 25-30%", at Max "way closer to 50%", and 40% with Vanilla
// vehicles at Max too. The other sliders count against it, so with those at 50 it is two in three.
constexpr double kNormalExtra = .38;  // against 1 for the game's own on Normal: 27.5%
constexpr double shareOf(const int (&set)[Rows]) {
    double others = 0, all = 0, top = 0;
    for (int r = Everyday; r < Kinds; r++)
        if (r != Custom) others += kShare[r] * set[r] / kUsual, all += kShare[r], top = set[r] > top ? set[r] : top;
    others /= all;
    top /= kUsual;
    const double least = top > 1 ? 1 + .5 * (top - 1) : top;  // one kind alone is all of the traffic too
    if (others < least) others = least;
    const double ours = set[Extra] <= kUsual ? kNormalExtra * set[Extra] / kUsual : kNormalExtra + (1 - kNormalExtra) * (set[Extra] - kUsual) / (kMostAmount - kUsual);
    return ours <= 0 ? 0 : ours / (ours + others);
}
constexpr double kBikesOfOurs = .1;  // half of the mod's models are motorcycles: that many of its vehicles, no more
constexpr double kOutOfPlace = .15; // what fits less than this, against the best there is, hardly comes at all
constexpr double kAsWell = .5;      // one that is mainly of another kind: those the kind is about come first
constexpr double kAnywhere = .3;   // the mod's fit at least this much in any neighborhood, or the same few would come again and again
constexpr double kSlowWeight = .1;   // where every other model counts 1
constexpr double kFullFrom = .6;  // from here on whole groups change: in a long one a few supercars among many others would hardly be chosen
// FITTING: how well each kind fits where the player is, 1 as well as anywhere. It counts less the higher a slider is, and nothing from 160 on.
constexpr double kFitsAll[Rows] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
constexpr Plan planOf(const int (&set)[Rows], bool onlyAdded, const double (&fitting)[Rows] = kFitsAll, bool patriots = false) {
    Plan p;
    if (patriots) return p.patriots = p.on = true, p;  // whatever the other settings
    int levels[Rows] = {}, amounts[Rows] = {}, top = 0;
    bool less = false;
    for (int r = 0; r < Rows; r++) amounts[r] = r == Custom ? 0 : set[r];  // Custom does nothing yet: as if it were off
    for (int r = Everyday; r < Kinds; r++) {
        if (r == Custom) continue;
        top = amounts[r] > top ? amounts[r] : top, less = less || amounts[r] < kUsual;
    }
    // The kinds only say what the traffic is made of, however low they all are: how much there is goes by Traffic density
    if (top > 0 && top < kUsual)
        for (int r = Everyday; r < Kinds; r++) amounts[r] = (amounts[r] * kUsual + top - 1) / top;
    for (int r = 0; r < Rows; r++) levels[r] = levelFrom(amounts[r]);
    if (levels[All] == Off) return p;
    p.anywhere = kAnywhere;
    const bool lone = alone(levels);
    const auto above = [&](int r) { return amounts[r] > kUsual ? static_cast<double>(amounts[r] - kUsual) / (kMostAmount - kUsual) : 0.0; };
    const auto below = [&](int r) { return amounts[r] < kUsual ? static_cast<double>(amounts[r]) / kUsual : 1.0; };
    const auto fits = [&](int r) { const double much = above(r) < .6 ? above(r) / .6 : 1; return much + (1 - much) * fitting[r]; };  // from 160 on it is all the slider
    for (int r = Everyday; r < Kinds; r++) p.slider[r] = above(r) < .6 ? above(r) / .6 : 1;
    p.only = onlyAdded || lone, p.wild = p.only || amounts[Extra] > 0, p.gentle = !p.only && amounts[Extra] <= kUsual;
    // Custom isn't in it: those are what they are by their paint, and that isn't known here yet
    for (int r = Everyday; r < Kinds; r++) p.usable[r] = r != Custom && levels[Extra] != Off;  // the mod's go by Additional alone, whatever their kind is set to (2026-12-25)
    if (p.only) {
        for (int r = Everyday; r < Kinds; r++) {
            p.gone[r] = 1;
            p.fill[r] = p.usable[r];
            p.on = p.on || p.fill[r] > 0;
        }
        return p;
    }
    p.extra = shareOf(set);
    p.spread = amounts[Extra] <= kUsual ? 0 : above(Extra) < .6 ? above(Extra) / .6 : 1;
    double rest = 1, sum = 0;
    for (int r = Everyday; r < Kinds; r++)
        if (r != Custom) p.want[r] = kMostWanted * above(r) * fits(r), p.want[r] = p.want[r] < kMostWanted ? p.want[r] : kMostWanted, sum += p.want[r], rest *= 1 - p.want[r];
    for (double& w : p.want) w = sum > 0 ? w / sum * (1 - rest) : 0;
    p.filled = top > 0 && less;
    for (int r = Everyday; p.filled && r < Kinds; r++) p.gone[r] = 1 - below(r), p.fill[r] = r == Custom ? 0 : kShare[r] * below(r) * (1 + 9 * above(r)) * fits(r);
    p.on = p.extra > 0 || sum > 0;
    for (const double f : p.fill) p.on = p.on || f > 0;
    return p;
}

// Whether the game's own of a kind are kept off the road now.
constexpr bool rests(const int (&set)[Rows], bool filled, int row, uint64_t time) { return filled ? set[row] <= 0 : keptOffAt(set[row], row, time); }

class Mixer {
public:
    struct Ours { uint64_t key; double weight; uint64_t areas; };
    std::vector<uint64_t> own[Rows];   // the game's models of each kind that may be put in
    std::vector<Ours> added[Rows];     // and the mod's, with how often each comes
    bool enoughBikes = false;            // of motorcycles there are enough on the roads: none of the mod's in the place of a car (see Streets)
    std::set<uint64_t> resting, away;  // models kept off for a while, and those of them that aren't to stand in the lists meanwhile (see Streets)
    uint64_t here = 0;                 // the areas the player is in, for the slow ones and the builders'
    uint64_t country = 0;              // which areas aren't the city
    int hood = HoodAny;                // the sort of neighborhood the player is in
    std::map<uint64_t, int> styles;    // the sort of vehicle each model is
    int (*rowOf)(uint64_t key) = nullptr;      // its kind, 0: none the settings know, never touched
    std::map<uint64_t, uint32_t> also;         // the kinds each counts as besides, a bit each
    bool (*police)(uint64_t key) = nullptr;    // whether the police has that model too
    bool (*asks)(uint64_t key) = nullptr;      // whether the game can be asked to let go of that one; none: always

    // Every kind it is, a bit each
    uint32_t kinds(uint64_t key) const {
        const int r = rowOf(key);
        const auto a = also.find(key);
        return r <= 0 ? 0 : 1u << r | (a == also.end() ? 0 : a->second);
    }
    static bool usable(const Plan& plan, uint32_t of) {
        for (int r = Everyday; r < Kinds; r++)
            if (of >> r & 1 && plan.usable[r]) return true;
        return false;
    }
    // Whether one that stands in a list may drive around at all with these settings
    bool comes(const Plan& plan, uint64_t key) const {
        const uint32_t of = kinds(key);
        if (!of || (counts(key) && usable(plan, of))) return true;
        for (int r = Everyday; r < Kinds; r++)
            if (of >> r & 1 && !plan.only && plan.gone[r] < 1) return true;
        return false;
    }
    bool outside() const { return (here & country) != 0; }  // of the city
    // How well one of the mod's fits here, at least LEAST; but those for the rich don't come elsewhere just to have more of them
    double fitOfOurs(uint64_t key, double least) const { return forTheRich(key) ? fit(key, hood) : least + (1 - least) * fit(key, hood); }
    double fit(uint64_t key, int in) const {
        if (forTheRich(key)) return kRichFit[in] / 100.0;
        if (anywhereAlike(key) || (key == kCheetah && in == HoodRich)) return .5;
        const auto s = styles.find(key);
        return kFit[s == styles.end() ? StyleAny : s->second][in] / 100.0;
    }
    // How well each kind fits here: against how it does on average
    void fitting(double (&out)[Rows]) const {
        for (int r = 0; r < Rows; r++) {
            double now = 0, all = 0;
            for (const uint64_t key : own[r]) {
                now += fit(key, hood);
                for (int h = HoodRich; h < Hoods; h++) all += fit(key, h) / (Hoods - HoodRich);
            }
            out[r] = hood == HoodAny || all <= 0 ? 1 : std::clamp(now / all, .2, 2.0);
        }
    }

    struct Seen { int slots = 0, groups = 0, fit = 0, stale = 0; } seen;  // fit: groups it may change. stale: slots with a model that is in their lists no more
    int changed() const { return static_cast<int>(std::count_if(m_all.begin(), m_all.end(), [](const Change& c) { return c.state != Back; })); }
    uint64_t asked = 0;                // a model the mod adds: whether the game's own lists here have it too,
    bool theirs = true;                // so that not every one of them is the mod's. TRUE too while that isn't known
    int refused = 0, failed = 0;       // failed: since the lists were last all the game's own. Too many, and nothing more is put in
    void (*told)(const sp::groups::Group& g, bool fits) = nullptr;  // each group once, when it is first used
    std::vector<uint64_t> others;      // the models of those slots
    std::vector<std::vector<uint64_t>> lists;  // what may come of each list in use, once each

    // Now and then, twice a second at most: half of a change is made in one turn and half in the next (see step).
    void turn(const Plan& plan) {
        std::vector<sp::groups::Slot> slots;
        m_more = plan.boost > (m_more ? 0 : .04);  // not back and forth
        others.clear(), lists.clear(), seen = {}, theirs = true;
        if (!plan.on) {
            for (Change& c : m_all) c.wanted = false;
            if (m_all.empty()) return void(failed = 0);
        }
        if (!sp::groups::slots(slots)) return finish();
        std::vector<uint32_t> used;
        for (const auto& s : slots) used.insert(used.end(), s.groups.begin(), s.groups.end());
        // Those changed before too: they may be there for another area, or are to be put back
        for (const Change& c : m_all) used.push_back(c.group.index);
        std::sort(used.begin(), used.end()), used.erase(std::unique(used.begin(), used.end()), used.end());
        // One no slot has had for a minute is put back, or they would add up on a long drive
        for (const auto& s : slots)
            for (const uint32_t g : s.groups) m_seenAt[g] = m_turn;
        m_turn++;
        bool had = false, all = true;
        std::vector<uint32_t> direct;  // those of the slots themselves
        for (const auto& s : slots)
            if (s.kind != sp::groups::kOfTheArea) direct.insert(direct.end(), s.groups.begin(), s.groups.end());
        std::sort(direct.begin(), direct.end());
        m_holding.clear(), m_stands.clear(), m_put.clear();
        for (const auto& s : slots)
            if (s.key && counts(s.key)) m_holding[s.key].push_back(&s.groups);
        for (const Change& c : m_all)
            if (const auto last = m_seenAt.find(c.group.index); c.wanted && last != m_seenAt.end() && last->second + 1 == m_turn) m_put[c.key]++;
        std::vector<std::vector<uint64_t>> become(used.size());  // the models of each once all is done; none: a group that isn't changed
        for (size_t i = 0; i < used.size(); i++) {
            sp::groups::Group g;
            const auto last = m_seenAt.find(used[i]);
            const bool now = std::binary_search(direct.begin(), direct.end(), used[i]);  // a slot has it at this moment
            if (!sp::groups::read(used[i], g)) { all = all && !now; continue; }
            for (uint32_t k = 0; now && k < g.all.size(); k++) {
                const auto put = std::find_if(m_all.begin(), m_all.end(), [&](const Change& c) { return c.group.index == used[i] && c.i == k; });
                had = had || (put == m_all.end() ? g.all[k].key : put->was.key) == asked;
            }
            const bool fits = mix(g, last != m_seenAt.end() && m_turn - last->second <= kKeepTurns ? plan : Plan{}, become[i]);
            seen.fit += fits;
            if (told && std::find(m_told.begin(), m_told.end(), g.hash) == m_told.end()) m_told.push_back(g.hash), told(g, fits);
        }
        theirs = had || !all;
        seen.slots = static_cast<int>(slots.size()), seen.groups = static_cast<int>(used.size());
        for (const auto& s : slots) {
            std::vector<uint64_t> may2;
            bool in = s.groups.empty() || !s.key || !rowOf(s.key), known = true;
            for (const uint32_t g : s.groups) {
                const auto& now = become[static_cast<size_t>(std::lower_bound(used.begin(), used.end(), g) - used.begin())];
                known = known && !now.empty(), in = in || has(now, s.key);
                for (const uint64_t k : now)
                    if (!has(may2, k) && comes(plan, k)) may2.push_back(k);
            }
            if (known && !may2.empty()) lists.push_back(std::move(may2));
            if (!in && known && plan.on) {
                seen.stale++;
                if (!asks || asks(s.key)) others.push_back(s.key);
            }
        }
        finish();
    }
    // One of the mod's cars. Its motorcycles don't count: the game has nearly all of those itself.
    bool counts(uint64_t key) const {
        for (int r = Everyday; r < Kinds; r++)
            for (const Ours& o : added[r])
                if (o.key == key) return r != Bikes;
        return false;
    }
    uint32_t clock = 0;                // seconds: every some minutes each group gets others of the mod's, or a street would always have the same
    // At once: before the mod is taken away.
    void putBack(void (*pause)() = nullptr) {
        for (Change& c : m_all) c.wanted = false;
        for (int i = 0; i < 3 && !m_all.empty(); i++) {
            if (i && pause) pause();
            finish();
        }
        m_all.clear();
    }
    void forget() { m_all.clear(); }
    static constexpr uint64_t kThePatriot = 0x4F973E5E23201EB3ull;

private:
    enum State { Fresh, Cleared, In, Back };  // Cleared: the fixed look is gone, the model still the game's. Back: the model is the game's again, its look not yet
    struct Change { sp::groups::Group group; uint32_t i = 0; sp::groups::Entry was; uint64_t key = 0; State state = Fresh; bool wanted = true; uint32_t why = 0; int hood = 0; bool outside = false; };  // WHY, HOOD, OUTSIDE: what it was chosen for
    std::vector<Change> m_all;
    static constexpr uint32_t kOthersAfter = 600;  // s
    std::map<uint64_t, int> m_put;  // how often each of the mod's stands in the lists in use: rather one that doesn't yet
    // One of the mod's that is loaded needs to stand in the lists of its slot only once. All other places are for those that aren't loaded yet, so that
    // a slot that chooses again seldom gets one that is there already
    std::map<uint64_t, std::vector<const std::vector<uint32_t>*>> m_holding;  // the lists of the slots that have it; only during a turn
    std::map<uint64_t, std::vector<uint32_t>> m_stands;                       // the groups it stands in so far, this turn
    bool needed(uint64_t key, uint32_t group) const {
        const auto h = m_holding.find(key);
        if (h == m_holding.end()) return true;
        const auto s = m_stands.find(key);
        return std::any_of(h->second.begin(), h->second.end(), [&](const std::vector<uint32_t>* of) {
            const auto in = [&](uint32_t g) { return std::find(of->begin(), of->end(), g) != of->end(); };
            return in(group) && (s == m_stands.end() || std::none_of(s->second.begin(), s->second.end(), in));
        });
    }
    std::vector<uint32_t> m_told;
    static constexpr uint64_t kKeepTurns = 120;
    std::map<uint32_t, uint64_t> m_seenAt;  // by a group's number: the turn it was last in a slot
    uint64_t m_turn = 0;
    bool m_more = false;  // the roads have too few of the mod's

    static bool has(const std::vector<uint64_t>& list, uint64_t key) { return std::find(list.begin(), list.end(), key) != list.end(); }
    static uint32_t scramble(uint32_t a, uint32_t b) {
        uint32_t h = (a ^ b * 0x9E3779B9u) * 0x85EBCA6Bu;
        return (h ^ h >> 13) * 0xC2B2AE35u >> 8;
    }
    // Which of the mod's: by how often each comes, or all alike. 0: none it may be
    bool fits(uint64_t key) const { return (here & country) || std::find(std::begin(kBuilders), std::end(kBuilders), key) == std::end(kBuilders); }
    // Not the construction lift: the author can do without heavy machines (2026-12-25), and it only got in the way
    bool may(const Ours& o) const { return o.key != 0xE335F1738A073FEBull && (!slow(o.key) || (o.areas & here)); }
    // How often it comes; in the areas the list has for it, twice as much
    double weight(const Plan& plan, const Ours& o) const {
        return often(o.key, plan.spread) * (!plan.wild ? o.weight : slow(o.key) ? kSlowWeight : 1) * (!slow(o.key) && (o.areas & here) ? 2 : 1) * (o.key == kRiata && !outside() ? kRiataInCity : 1);
    }
    // The more of it there is already for how often it is to come, the less
    double rarer(uint64_t key, double w) const {
        if (m_holding.count(key)) w *= .03;
        const auto a = m_put.find(key);
        return a == m_put.end() || w <= 0 ? w : w / (1 + 2 * a->second / w);
    }
    struct Choice { uint64_t key; double weight, fit; };
    // One of them, by weight and by how well it fits. Each has a draw of its own, always the same for the same place in a group: in another
    // neighborhood only those change that have to. First those the group doesn't have, but rather one twice than one that doesn't belong.
    static uint64_t pick(const std::vector<Choice>& of, uint32_t seed, const std::vector<uint64_t>& taken) {
        double top = 0;
        for (const Choice& c : of) top = std::max(top, c.fit);
        const auto draw = [&](uint64_t key, uint32_t salt) { return (scramble(seed, static_cast<uint32_t>(key ^ key >> 32) + salt) + .5) / 16777216; };
        for (int pass = 0; pass < 2; pass++) {
            double least = 1e300;
            uint64_t best = 0;
            for (const Choice& c : of) {
                if (c.weight <= 0 || c.fit <= 0 || (!pass && has(taken, c.key))) continue;
                if (c.fit < top * kOutOfPlace && draw(c.key, 1) >= c.fit / top) continue;
                const double at = -std::log(draw(c.key, 0)) / (c.weight * c.fit);
                if (at < least) least = at, best = c.key;
            }
            if (best) return best;
        }
        return 0;
    }
    uint64_t oneOfOurs(const Plan& plan, int as, uint32_t seed, const std::vector<uint64_t>& taken, bool same = false) const {
        // In the place of its like: a motorcycle for a motorcycle, a truck for a truck
        const auto like = [](int r) { return r == Bikes || r == Work || r == Pickups ? r : static_cast<int>(Everyday); };
        // Few motorcycles in the place of anything; if there are only those, or none, then it is what there is
        bool bikes = plan.wild && scramble(seed, 77) < kBikesOfOurs * 16777216;
        // SAME: a car for a car and a motorcycle for a motorcycle, or with each exchange there would be more of them
        if (same) bikes = as == Bikes;
        // No car left: then the game's own stays, and no motorcycle comes instead
        if (enoughBikes && bikes && !same && !plan.only) return 0;
        const int sides = plan.wild && !same && (bikes || plan.only) ? 2 : 1;  // before BIKES turns: a motorcycle came wherever there was no car
        for (int side = 0; side < sides; side++, bikes = !bikes) {
            std::vector<Choice> of;
            for (int r = Everyday; r < Kinds; r++)
                for (const Ours& o : added[r])
                    if (usable(plan, kinds(o.key)) && may(o) && !resting.count(o.key) && !(rare(o.key, plan.spread) && !plan.only && m_put.count(o.key)) && (plan.wild ? (r == Bikes) == bikes : like(slow(o.key) ? static_cast<int>(Everyday) : r) == like(as))) of.push_back({o.key, rarer(o.key, weight(plan, o)), fitOfOurs(o.key, plan.anywhere)});
            if (const uint64_t key = pick(of, seed, taken)) return key;
        }
        return 0;
    }
    // What is to stand where in one group: always the same for the same settings. BECOME: its models then. FALSE: not a group for it.
    bool mix(sp::groups::Group& now, const Plan& plan, std::vector<uint64_t>& become) {
        const uint32_t n = static_cast<uint32_t>(now.all.size());
        std::vector<Change*> mine(n);
        for (Change& c : m_all)  // the game has put the group somewhere else: what was changed is gone with the old one
            if (c.key && c.group.index == now.index && (c.group.at != now.at || c.group.entries != now.entries || c.group.hash != now.hash)) c.key = 0, c.wanted = true, refused++;
        for (Change& c : m_all)
            if (c.key && c.group.at == now.at && c.group.entries == now.entries && c.group.hash == now.hash && c.i < n) mine[c.i] = &c;
        for (uint32_t i = 0; i < n; i++)
            if (mine[i] && mine[i]->state == In && now.all[i].key != mine[i]->key)  // the game has set it again itself: as it is now
                mine[i]->key = 0, mine[i]->wanted = true, mine[i] = nullptr, refused++, failed++;
        std::vector<sp::groups::Entry> was = now.all;
        for (uint32_t i = 0; i < n; i++)
            if (mine[i]) was[i] = mine[i]->was;
        // Left alone: police cars, groups of models the settings don't know, and those of nothing but those
        int known = 0, civil = 0, different = 0;
        for (uint32_t i = 0; i < n; i++) {
            const uint64_t key = was[i].key;
            known += rowOf(key) > 0, civil += rowOf(key) > 0 && !police(key);
            different += std::none_of(was.begin(), was.begin() + i, [&](const sp::groups::Entry& e) { return e.key == key; });
        }
        const int size = static_cast<int>(n);
        if (!civil || civil * 2 < known || known * 2 < size) return false;
        const bool alike = n >= 3 && different * 5 < size * 3;  // one model in many looks, such as the taxis: only where whole groups change
        std::vector<uint32_t> order(n);
        for (uint32_t i = 0; i < n; i++) order[i] = i;
        std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return scramble(now.hash, a) < scramble(now.hash, b); });
        const auto dice = [&](uint32_t salt) { return scramble(now.hash, salt) / 16777216.0; };
        const auto count = [&](double part, uint32_t salt) { return static_cast<int>(part * n + dice(salt)); };
        const uint32_t others3 = (clock + now.hash % kOthersAfter) / kOthersAfter * 0x10000;  // not all groups at the same moment
        std::vector<uint64_t> put(n), taken;
        for (const auto& e : was) taken.push_back(e.key);
        const auto ofOurs = [&](uint64_t key) { return std::any_of(std::begin(added), std::end(added), [&](const auto& list) { return std::any_of(list.begin(), list.end(), [&](const Ours& o) { return o.key == key; }); }); };
        // One that was chosen for the same reasons stays, or it would go whenever another list comes into use
        uint32_t why = scramble(static_cast<uint32_t>(plan.extra * 1000) * 2 + plan.only, others3);
        for (const double f : plan.fill) why = scramble(why, static_cast<uint32_t>(f * 1000));
        for (const double w : plan.want) why = scramble(why, static_cast<uint32_t>(w * 1000));
        const auto still = [&](uint64_t key) { return std::any_of(std::begin(added), std::end(added), [&](const auto& list) { return std::any_of(list.begin(), list.end(), [&](const Ours& o) { return o.key == key && may(o) && !away.count(key); }); }); };
        // In another neighborhood only those change that hardly fit there
        const auto before = [&](uint32_t i) -> uint64_t { return mine[i] && mine[i]->why == why && !(enoughBikes && !plan.only && rowOf(mine[i]->key) == Bikes && rowOf(was[i].key) != Bikes) && still(mine[i]->key) && !has(taken, mine[i]->key) && (mine[i]->hood == hood || fit(mine[i]->key, hood) >= .4) && (mine[i]->key != kRiata || mine[i]->outside == outside()) ? mine[i]->key : 0; };
        // What stands there already if it is still good, or another; that one too if the other would only be one that is loaded as well
        const auto choice = [&](uint32_t i, auto&& other) -> uint64_t {
            const uint64_t old = before(i);
            uint64_t key = old && needed(old, now.index) ? old : other();
            if (old && key != old && (!key || m_holding.count(key))) key = old;
            if (key && key != old) m_put[key]++;
            if (key && m_holding.count(key)) m_stands[key].push_back(now.index);
            return key;
        };
        // How much there is of each kind among the mod's
        double models[Rows] = {}, cars = 0;
        Plan all;
        all.wild = true, all.only = plan.only, all.spread = plan.spread;
        for (int r = 0; r < Rows; r++) {
            for (const Ours& o : added[r]) {  // one of two kinds counts half for each
                int n2 = 0;
                const uint32_t of = kinds(o.key);
                for (int k = Everyday; k < Kinds; k++) n2 += of >> k & 1 && plan.usable[k];
                for (int k = Everyday; k < Kinds && may(o); k++)
                    if (of >> k & 1 && plan.usable[k]) models[k] += weight(all, o) * fit(o.key, hood) / n2;
            }
        }
        for (int r = 0; r < Rows; r++) cars += r == Bikes ? 0 : models[r];
        // One of kind R at place I. Each model once, until all of them are there
        const auto place = [&](uint32_t i, int r) {
            uint64_t key = 0;
            if (plan.only && plan.usable[r] && models[r] > 0) {
                Plan one;
                one.usable[r] = true, one.wild = true, one.only = plan.only, one.anywhere = std::max(plan.slider[r], kAnywhere);
                key = choice(i, [&] { return oneOfOurs(one, r, scramble(now.hash, 5000 + i + others3), taken); });
            }
            if (!key && !plan.only && !own[r].empty()) {
                std::vector<Choice> of;
                for (const uint64_t k : own[r])
                    if (fits(k) && !away.count(k)) of.push_back({k, rowOf(k) == r ? 1 : kAsWell, plan.slider[r] + (1 - plan.slider[r]) * fit(k, hood)});
                key = pick(of, scramble(now.hash, 7000 + i), taken);
            }
            if (key) put[i] = key, taken.push_back(key);
        };
        const auto choose = [&](const double (&weights)[Rows], double at) {
            double sum = 0;
            for (const double w : weights) sum += w;
            for (int r = 0; r < Rows; r++)
                if (weights[r] > 0 && (at -= weights[r] / sum) < 0) return r;
            return 0;
        };
        // What the game has there itself and the mod has too stays. But the game has whole groups of motorcycles, nearly all of them the mod's as well:
        // with Motorcycles off and the mod's up, half of all there was were motorcycles (seen in the game, 2026-12-25). So of those only as many as of the mod's.
        const auto stays = [&](uint32_t i) {
            return ofOurs(was[i].key) && !(plan.wild && rowOf(was[i].key) == Bikes && dice(4000 + i) < plan.gone[Bikes] * (1 - kBikesOfOurs));
        };
        // 1. Those of the kinds that are off, or low, make room
        double fill[Rows] = {}, sum = 0, wanted = 0;
        if (cars > 0) models[Bikes] = std::min(models[Bikes], cars * kBikesOfOurs / (1 - kBikesOfOurs));
        for (int r = 0; r < Rows; r++) {
            fill[r] = plan.only ? plan.fill[r] * models[r] : plan.fill[r];
            sum += fill[r], wanted += plan.want[r];
        }
        // 0: stays. The game's own Patriots are the military's, whatever the settings; and the buses are its public transport
        const auto kindAt = [&](uint32_t i) { return special(was[i].key) || was[i].key == kThePatriot || (bus(was[i].key) && !plan.only) ? 0 : rowOf(was[i].key); };
        for (const uint32_t i : order) {
            const int r = kindAt(i);
            if (sum <= 0 || r <= 0) continue;
            const uint32_t of = kinds(was[i].key);
            double gone = 1;  // it stays as much as the kind of it that stays most
            for (int k = Everyday; k < Kinds; k++)
                if (of >> k & 1) gone = std::min(gone, plan.gone[k]);
            if (dice(2000 + i) >= gone || (stays(i) && usable(plan, of))) continue;
            if (const int k = choose(fill, dice(2500 + i))) place(i, k);
        }
        // 2. For the kinds above Normal: some of a group, or with much of it whole groups
        const bool whole = wanted >= kFullFrom;
        int many = wanted <= 0 || (alike && !whole) ? 0 : whole ? (dice(1001) < wanted ? size : 0) : count(wanted, 1001);
        for (const uint32_t i : order) {
            if (many <= 0) break;
            const int r = kindAt(i);
            if (r <= 0) continue;
            many--;
            const int k = choose(plan.want, dice(3000 + i));
            if (k && !(kinds(put[i] ? put[i] : was[i].key) >> k & 1)) place(i, k);
        }
        // 3. The mod's by themselves: a few, each in the place of its like, unless there is to be a lot of them
        const bool work = std::all_of(was.begin(), was.end(), [&](const sp::groups::Entry& e) { return rowOf(e.key) == Work; });
        int ours = plan.extra <= 0 || (plan.gentle && (alike || (n < 3 && work))) ? 0 : count(std::clamp(plan.extra + plan.boost, 0.0, .97), 1002);
        for (uint32_t i = 0; i < n; i++) ours -= put[i] ? counts(put[i]) : kindAt(i) && counts(was[i].key) && stays(i);  // not the game's own golf cart
        for (const uint32_t i : order) {
            if (ours <= 0) break;
            const int r = put[i] ? rowOf(put[i]) : kindAt(i);
            if (r <= 0 || (put[i] ? ofOurs(put[i]) : stays(i))) continue;
            if (const uint64_t key = choice(i, [&] { return oneOfOurs(plan, r, scramble(now.hash, 6000 + i + others3), taken); })) put[i] = key, taken.push_back(key), ours--;
        }
        // 4. One that is away has another of its like in its place, so that a list never runs out of what may come
        for (const uint32_t i : order) {
            const uint64_t key = put[i] ? put[i] : was[i].key;
            const int r = rowOf(key);
            if (!plan.on || plan.patriots || r <= 0 || special(key) || !away.count(key) || (!put[i] && !kindAt(i))) continue;
            uint64_t other = 0;
            // While the roads have too few of the mod's it is one of those
            if (counts(key) || plan.only || m_more) other = choice(i, [&] { return oneOfOurs(plan, r, scramble(now.hash, 8000 + i + others3), taken, true); });
            if (!other && !counts(key) && !plan.only) {
                std::vector<Choice> of;
                for (const uint64_t k : own[r])
                    if (fits(k) && !resting.count(k)) of.push_back({k, rowOf(k) == r ? 1 : kAsWell, plan.slider[r] + (1 - plan.slider[r]) * fit(k, hood)});
                other = pick(of, scramble(now.hash, 9000 + i), taken);
            }
            if (other) put[i] = other, taken.push_back(other);
        }
        // The TEST tab's switch: also in the place of what otherwise stays, as all of that is kept off then
        for (uint32_t i = 0; plan.patriots && i < n; i++)
            if (rowOf(was[i].key) > 0 && !bus(was[i].key)) put[i] = kThePatriot;
        for (uint32_t i = 0; i < n; i++) {
            if (put[i] == was[i].key) put[i] = 0;
        }
        for (uint32_t i = 0; i < n; i++) {
            if (mine[i]) {
                mine[i]->wanted = put[i] == mine[i]->key;
                if (mine[i]->wanted) mine[i]->why = why, mine[i]->hood = hood, mine[i]->outside = outside();
            } else if (put[i] && m_all.size() + m_fresh.size() < 4000 && failed < 300) {
                Change c;
                c.group = now, c.group.all.clear(), c.i = i, c.was = now.all[i], c.key = put[i], c.why = why, c.hood = hood, c.outside = outside();
                m_fresh.push_back(c);
            } else {
                put[i] = 0;
            }
            become.push_back(put[i] ? put[i] : was[i].key);
        }
        return true;
    }
    std::vector<Change> m_fresh;
    // One write for each, so that whoever reads the two halves of an entry in between never gets one model with another's look.
    void step(Change& c) {
        const auto write = [&](bool look, uint64_t before, uint64_t value) { return sp::groups::write(c.group, c.i, look, before, value); };
        const auto lost = [&] { refused++, failed++, c.key = 0; };  // the game has changed it itself: left as it is now
        if (c.wanted) {
            if (c.state == Fresh && c.was.look) write(true, c.was.look, 0) ? void(c.state = Cleared) : lost();
            else if (c.state == Fresh || c.state == Cleared || (c.state == Back && c.was.look)) write(false, c.was.key, c.key) ? void(c.state = In) : lost();
            return;
        }
        if (c.state == In) {
            if (!write(false, c.key, c.was.key)) return lost();
            c.state = c.was.look ? Back : Fresh;
        } else if (c.state != Fresh) {
            if (!write(true, 0, c.was.look)) return lost();
            c.state = Fresh;
        }
        if (c.state == Fresh) c.key = 0;
    }
    void finish() {
        m_all.insert(m_all.end(), m_fresh.begin(), m_fresh.end()), m_fresh.clear();
        for (Change& c : m_all)
            if (c.key && !(c.wanted && c.state == In)) step(c);
        m_all.erase(std::remove_if(m_all.begin(), m_all.end(), [](const Change& c) { return !c.key; }), m_all.end());
    }
};

// What really drives and stands around, and what follows from it. The lists only say what the game may choose: it goes on with what it has loaded, and has
// lists the mod leaves alone. So the part of the mod's cars is measured on the roads, and the lists get more or fewer of them until it is what the settings
// ask for; and a model that there are enough of is kept off for a while (2026-12-25: "I dont want to see duplicates super often but it would still
// make sense for common cars to show up a little bit more"). Those already there stay until the player is away.
class Streets {
public:
    struct Car { uint64_t key; bool driven; };
    int all = 0, ours = 0, parked = 0, most = 0, kinds = 0;  // driven now: of kinds the settings know; the mod's; how many of the commonest; how many different
    uint64_t mostOf = 0;
    int begun = 0;  // how often a model was sent to rest
    double share = 0, aim = 0, boost = 0;  // SHARE: ours of all, evened out over about a minute

    bool rests(uint64_t key, uint64_t now) const {
        const auto u = m_until.find(key);
        if (u == m_until.end() || now >= u->second) return false;
        const auto f = m_from.find(key);  // first out of the lists, then off the roads: a list of it alone would have nothing for a moment
        return f == m_from.end() || now >= f->second + kOutFirst;
    }
    int resting(uint64_t now) const { return static_cast<int>(std::count_if(m_until.begin(), m_until.end(), [&](const auto& u) { return now < u.second; })); }
    void clear() { *this = {}; }
    // For the lists, before each turn of theirs
    void tell(Mixer& mixer) const {
        mixer.resting.clear(), mixer.away = m_away, mixer.enoughBikes = m_enoughBikes;
        for (const auto& u : m_until) mixer.resting.insert(u.first);
    }

    // Every second, with all vehicles that are whole within 300 m. The mixer's lists are to be those of PLAN.
    void look(uint64_t now, const std::vector<Car>& cars, const Mixer& mixer, const Plan& plan) {
        std::map<uint64_t, std::pair<int, int>> each;  // driven, parked
        all = ours = parked = most = 0, mostOf = 0;
        int bikes = 0;
        for (const Car& c : cars) {
            if (mixer.rowOf(c.key) <= 0 || special(c.key)) continue;
            auto& e = each[c.key];
            if (!c.driven) { e.second++, parked++; continue; }
            all++, ours += mixer.counts(c.key), bikes += mixer.rowOf(c.key) == Bikes, e.first++;
            if (e.first > most) most = e.first, mostOf = c.key;
        }
        kinds = static_cast<int>(std::count_if(each.begin(), each.end(), [](const auto& e) { return e.second.first > 0; }));
        std::erase_if(m_until, [&](const auto& u) { return now >= u.second; });
        if (!plan.on || plan.patriots) {
            m_until.clear(), m_away.clear(), m_enoughBikes = false, boost = share = aim = 0;
            return;  // Additional Off and all else at Normal: the game's own traffic, untouched
        }
        m_enoughBikes = all >= 8 && plan.want[Bikes] <= 0 && bikes > (m_enoughBikes ? kFewBikes : kMostBikes) * all;
        // The part of the mod's
        const double to = plan.only ? 1 : plan.extra;
        if (std::fabs(to - aim) > .02) aim = to, share = to, boost = .2 * to, m_left = std::min(m_left + 4, kAtOnce);  // other settings. Some stay the game's whatever the lists have
        if (aim > 0 && !plan.only && all >= 8) {
            share += .05 * (static_cast<double>(ours) / all - share);
            boost = std::clamp(boost + .015 * (aim * 1.05 - share), -.7 * aim, std::min(.97 - aim, kMostBoost));
        }
        struct Wish { double need; uint64_t key, how; };
        std::vector<Wish> wishes;
        const auto wish = [&](double need, uint64_t key, uint64_t how) { wishes.push_back({need, key, how}); };
        // 1. Rare ones: none more while one is around, nor for some minutes after
        for (const auto& [key, n] : each)
            if (rare(key, plan.spread) && mixer.counts(key)) wish(key == Mixer::kThePatriot || key == kCheetah ? 9 : 2.5, key, forTheRich(key) ? 360000 : key == Mixer::kThePatriot || anywhereAlike(key) ? 240000 : key == kCheetah ? 360000 : 120000);
        // Those for the rich are in some of the game's own lists too: where they hardly fit, none come at all
        if (aim > 0 && !mixer.lists.empty() && mixer.hood != HoodAny && kRichFit[mixer.hood] < 10)
            for (int r = Everyday; r < Kinds; r++)
                for (const Mixer::Ours& o : mixer.added[r])
                    if (forTheRich(o.key)) m_until[o.key] = std::max(m_until[o.key], now + 5000), m_away.insert(o.key);
        // 2. Those there are too many of, the worst first
        for (const auto& [key, n] : each) {
            const double there = n.first + .5 * n.second, enough = limit(key, mixer, plan);
            if (there > enough && !mixer.police(key) && (plan.only || !bus(key))) wish(there / enough, key, key == kSirius ? 90000 : fewer(key) ? kFewerRest : plain(key) ? kPlainRest : 45000);
        }
        // 3. While there are too few of the mod's: the commonest of the game's own make room
        if (aim > 0 && !plan.only && all >= 8 && share < .88 * aim) {
            std::vector<std::pair<int, uint64_t>> theirs;
            for (const auto& [key, n] : each)
                if (n.first > 0 && !mixer.counts(key) && !mixer.police(key) && !bus(key)) theirs.push_back({n.first, key});
            std::sort(theirs.rbegin(), theirs.rend());
            for (size_t i = 0; i < theirs.size() && i < kMakeRoom; i++) wish(1, theirs[i].second, 30000);
        }
        // Whatever of it the budget has room for, the most needed first. To go on resting costs nothing
        m_left = std::min(m_left + (m_last ? static_cast<double>(std::min<uint64_t>(now - m_last, 5000)) * kAMinute / 60000 : 0), kAtOnce), m_last = now;
        std::sort(wishes.begin(), wishes.end(), [](const Wish& a, const Wish& b) { return a.need > b.need; });
        size_t common = static_cast<size_t>(std::count_if(m_until.begin(), m_until.end(), [&](const auto& u) { return !rare(u.first, plan.spread); }));  // rare ones aren't needed to fill the roads
        // Never so many that a list has nothing left: the game would find no car for it, and the roads would empty
        // So if it would, others of its like take its place in the lists.
        const auto spare = [&](uint64_t key) {
            return std::all_of(mixer.lists.begin(), mixer.lists.end(), [&](const std::vector<uint64_t>& l) {
                if (std::find(l.begin(), l.end(), key) == l.end()) return true;
                const auto left = std::count_if(l.begin(), l.end(), [&](uint64_t k) { return k != key && !m_until.count(k); });
                return left >= (l.size() >= 3 ? 2 : 1);
            });
        };
        // Of the mod's cars there are few (some fifteen that aren't rare): most of them have to stay, or there are none to make up its part
        // With only the mod's those five are as good as any: held back like this all of them rested at once, and the roads emptied
        const auto held = [&](uint64_t key) { return key == kSirius || (!plan.only && plain(key)); };
        int mine = 0, resting2 = 0;
        for (int r = Everyday; r < Kinds; r++)
            for (const Mixer::Ours& o : mixer.added[r])
                if (r != Bikes && !slow(o.key) && !rare(o.key, plan.spread) && !held(o.key)) mine++, resting2 += static_cast<int>(m_until.count(o.key));
        // The Patriot, the Cheetah and the Sirius rest whenever they have to: the others leave room for them
        const auto room = [&] { return m_until.size() + !m_until.count(Mixer::kThePatriot) + !m_until.count(kCheetah) + !m_until.count(kSirius) < kMostAtAll; };
        for (const Wish& w : wishes) {
            const bool few = mixer.counts(w.key) && !rare(w.key, plan.spread) && !held(w.key);
            if (few && !m_until.count(w.key) && resting2 >= std::max(2, static_cast<int>(mine * (1 - aim) * .4))) continue;
            if (w.need < 1.6 && !mixer.counts(w.key) && !m_until.count(w.key) && !spare(w.key)) continue;  // the game's own: not if a list would have too little left, unless there are far too many
            const auto u = m_until.find(w.key);
            if (u != m_until.end()) u->second = w.need < 1.2 && !rare(w.key, plan.spread) ? u->second : std::max(u->second, now + w.how);
            else if (w.key == Mixer::kThePatriot || w.key == kCheetah || w.key == kSirius || (m_left >= 1 && room() && (rare(w.key, plan.spread) || (!plan.only && plain(w.key)) || common < (w.need >= 1.6 ? kMostResting : kMostResting * 2 / 3)))) m_left = std::max(0., m_left - 1), common += !rare(w.key, plan.spread), begun++, m_until[w.key] = now + w.how, w.key != kSirius && w.key != kCheetah && w.key != Mixer::kThePatriot ? void(m_from[w.key] = now) : void(m_from.erase(w.key)), resting2 += few;
            if (m_until.count(w.key) && (mixer.counts(w.key) || !spare(w.key))) m_away.insert(w.key);
        }
        std::erase_if(m_away, [&](uint64_t k) { return !m_until.count(k); });
    }
    // So many of one model are fine: two of a sports car or a classic, three of what everybody drives. More of them where the settings want so many of so few
    // models that it can't be otherwise.
    double limit(uint64_t key, const Mixer& mixer, const Plan& plan) const {
        if (!plan.only && plain(key)) return std::max(kPlainFrom, all / kPlainPer) * (1 + kPlainSpread * plan.spread) * (fewer(key) ? kFewer : 1);
        if (!plan.only && (key == kSirius || (key == kRiata && !mixer.outside()))) return 1;
        const int row = mixer.rowOf(key);
        const bool common = row == Everyday || row == Pickups || row == Work;
        // On a busy road each of the models that are out is there more often, or none would be left to come
        const double each = static_cast<double>(all) / std::max(kinds, 20), usual = common ? std::max(3., 1.5 * each) : std::max(2., each);
        double part = 0;
        if (mixer.counts(key)) {
            double sum = 0;
            for (int r = Everyday; r < Kinds; r++)
                for (const Mixer::Ours& o : mixer.added[r]) sum += r == Bikes || slow(o.key) ? 0 : often(o.key, plan.spread);
            part = sum > 0 ? (plan.only ? 1 : plan.extra) * often(key, plan.spread) / sum : 0;
        } else {
            double fill = 0;
            for (const double f : plan.fill) fill += f;
            const uint32_t of = mixer.kinds(key);
            for (int r = Everyday; r < Kinds; r++)
                if (of >> r & 1 && !mixer.own[r].empty()) part = std::max(part, (plan.want[r] + (plan.filled && fill > 0 ? plan.fill[r] / fill : 0)) / static_cast<double>(mixer.own[r].size()));
        }
        return std::max(usual, std::ceil(1.3 * part * all));
    }

private:
    // Each model that begins to rest may make the game load another one, and too much of that is hitching: so many a minute, some more after a change of
    // settings, and never too many at a time, or there would be nothing left to drive around.
    static constexpr double kAMinute = 16, kAtOnce = 8;
    static constexpr double kMostBoost = .25;   // more only filled the lists with whatever of the mod's doesn't rest: motorcycles
    static constexpr double kFewBikes = .04, kMostBikes = .08;   // of all that drive: with more, no more of the mod's come in the place of a car, until there are fewer than the first
    static constexpr uint64_t kOutFirst = 2000;  // for the lists to have another in its place
    static constexpr size_t kMostResting = 22, kMostAtAll = 35, kMakeRoom = 3;  // AT ALL: the rare ones and the five of kPlain too
    std::map<uint64_t, uint64_t> m_from;  // since when. Not of those that are to stop at once
    std::set<uint64_t> m_away;
    double m_left = kAtOnce;
    bool m_enoughBikes = false;
    uint64_t m_last = 0;
    std::map<uint64_t, uint64_t> m_until;
};

}  // namespace vt
