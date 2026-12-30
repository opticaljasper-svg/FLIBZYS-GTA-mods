// What the dial works out about each car: its rev limit, its gears, its nitrous. Pure logic, tested without the game.
#pragma once
#include <array>
#include <utility>
#include <vector>
#include "logic.h"

namespace sp {

constexpr float kLimitMin = 2500, kLimitMax = 18000;  // rpm
constexpr float kDefaultLimit = 7000;
constexpr float kGearboxLimit = 5700;  // where the numbering of the gears starts until the limit is learnt: the one car measured

// Nitrous, for when its level can't be read from the game's memory. Full to empty was timed by the player by hand on one car
// (2026-12-22); filling, which starts at once, was read from the game (2026-12-23): 44.7% to 99.6% in 16.1 seconds.
// Assumed, not measured: that it also fills at once, and as fast, after a burst that didn't empty it.
constexpr double kNitrousSeconds = 3.8;
constexpr double kNitrousPause = 0;  // seconds after firing before it starts to fill
constexpr double kNitrousRefillPerSecond = 100 / 29.3;

// The dial's numbers: 0 to `top`, red from `red`, both in thousands of rpm.
struct Axis {
    float top = 9, red = kDefaultLimit / 1000;
};
inline bool operator==(const Axis& a, const Axis& b) { return a.top == b.top && a.red == b.red; }

// limit 0: not known. The limit rounded up to a thousand, and one more: 5700 gives 0 to 7.
inline Axis axisFor(float limit) {
    if (!inRange(limit, kLimitMin, kLimitMax)) return {};
    return {std::clamp(std::ceil(limit / 1000) + 1, kTopMin, kTopMax), limit / 1000};
}

// Slides from one scale to another, once, instead of jumping.
class AxisSlide {
public:
    void snap(const Axis& to) { from_ = goal_ = now_ = to, t_ = 1; }
    const Axis& update(double dt, const Axis& to, double seconds = 0.8) {
        if (!(to == goal_)) from_ = now_, goal_ = to, t_ = 0;
        t_ = std::min(1.0, t_ + dt / seconds);
        const float s = static_cast<float>(t_ * t_ * (3 - 2 * t_));
        now_ = t_ >= 1 ? goal_ : Axis{from_.top + (goal_.top - from_.top) * s, from_.red + (goal_.red - from_.red) * s};
        return now_;
    }

private:
    Axis from_, goal_, now_;
    double t_ = 1;
};

// Until the limit is known: revs that stay past the end of the scale widen it, and it only ever grows. The red zone goes
// ahead of the highest revs seen, as nothing is known about the real one. Never saved.
class Reach {
public:
    // TRUE when it grew. rpm: the real ones.
    bool feed(double dt, float rpm, float limit) {
        if (limit > 0) *this = Reach();
        const Axis now = axis();
        if (limit > 0 || now.top >= kTopMax || !(rpm / 1000 > (wide() ? now.red : now.top))) return past_ = 0, false;
        if ((past_ += std::min(dt, 0.1)) < 0.2) return false;  // a single odd reading isn't enough
        high_ = rpm, past_ = 0;
        return true;
    }
    bool wide() const { return high_ > 0; }
    Axis axis() const {
        if (!wide()) return {};
        const float top = std::min(std::ceil(high_ / 1000) + 1, kTopMax);
        return {top, top - 1};
    }

private:
    double past_ = 0;
    float high_ = 0;
};

// ---------- The rev limit ----------
// Learnt from the real revs in two ways:
//   - a flat top: the revs shoot up and stop dead. Standing still, or at full throttle with the speed still changing
//     (steady revs at a steady speed are only cruising).
//   - three upshifts at full throttle whose peaks agree within 3%. Without full throttle a shift says nothing.
// Nitrous takes the revs past the limit, so nothing counts while it fires or just after.
class LimitLearner {
public:
    void know(float limit) { limit_ = inRange(limit, kLimitMin, kLimitMax) ? limit : 0; }
    float limit() const { return limit_; }  // 0: not known

    // TRUE when the limit changed.
    bool feed(double dt, float rpm, float mps, bool firing, bool fullThrottle) {
        if (!(dt > 0) || !inRange(rpm, 0, 20000) || !inRange(mps, 0, 300)) return restart();
        boosted_ = firing ? 1.5 : boosted_ - dt;
        fullFor_ = fullThrottle ? fullFor_ + dt : 0;
        if (dt > 0.2) return restart();  // a hitch: what happened in between isn't known
        time_ += dt;
        past_[head_] = {time_, rpm, mps}, head_ = (head_ + 1) % past_.size(), count_ = std::min(count_ + 1, past_.size());
        if (boosted_ > 0) {
            flatFor_ = 0, flatAt_ = -1e9f;
            peaks_ = 0;
            count_ = 0;
            return false;
        }
        const float flat = flatTop(dt, rpm, mps), shift = flat > 0 ? 0 : upshift(rpm, mps);
        return take(std::max(flat, shift));
    }

private:
    struct Point {
        double time;
        float rpm, mps;
    };
    bool restart() {
        count_ = 0, flatFor_ = 0, flatAt_ = -1e9f;
        return false;
    }
    template <typename Fn>
    void recent(double seconds, Fn fn) const {
        for (size_t i = 0; i < count_; i++) {
            const Point& p = past_[(head_ + past_.size() - 1 - i) % past_.size()];
            if (time_ - p.time > seconds) return;
            fn(p);
        }
    }
    float flatTop(double dt, float rpm, float mps) {
        if (std::fabs(rpm - flatAt_) > 6) {
            float before = rpm;
            recent(0.11, [&](const Point& p) { before = p.rpm; });  // ends at the oldest: a tenth of a second ago
            rose_ = rpm - before;
            flatAt_ = rpm, flatFor_ = 0, slowest_ = fastest_ = mps, flatTicks_ = 0;
            return 0;
        }
        flatFor_ += dt, flatTicks_++;
        slowest_ = std::min(slowest_, mps), fastest_ = std::max(fastest_, mps);
        const bool full = fullFor_ > flatFor_;  // held part way, the revs are steady too, anywhere
        const bool still = fastest_ < 1.5f, pulling = fastest_ - slowest_ > 0.03f * fastest_;
        return full && rose_ >= 55 && flatFor_ >= 0.25 && flatTicks_ >= 4 && (still || pulling) ? flatAt_ : 0;
    }
    float upshift(float rpm, float mps) {
        if (fullFor_ < 0.7 || mps < 3) return 0;
        Point top{0, 0, 0};
        recent(0.4, [&](const Point& p) { if (p.rpm > top.rpm) top = p; });
        if (rpm > 0.88f * top.rpm || mps < 0.97f * top.mps) return 0;
        count_ = 0;  // one shift, one peak
        peak_[peaks_++ % 3] = top.rpm;
        if (peaks_ < 3) return 0;
        const auto [low, high] = std::minmax_element(peak_.begin(), peak_.end());
        return *high <= 1.03f * *low ? *high : 0;
    }
    // Once known, only a clearly higher one replaces it: the scale doesn't go back and forth.
    bool take(float found) {
        if (!inRange(found, kLimitMin, kLimitMax) || (limit_ > 0 && found <= 1.03f * limit_)) return false;
        limit_ = found;
        return true;
    }

    float limit_ = 0;
    double time_ = 0, boosted_ = 0, fullFor_ = 0, flatFor_ = 0;
    std::array<Point, 128> past_{};
    size_t head_ = 0, count_ = 0;
    float flatAt_ = -1e9f, rose_ = 0, slowest_ = 0, fastest_ = 0;
    int flatTicks_ = 0;
    std::array<float, 3> peak_{};
    unsigned peaks_ = 0;
};

// ---------- Gears from the revs ----------
// Revs divided by speed is a constant in each gear. It groups the steady readings, and lines the groups up with the
// gear count: exactly once every gear has been seen, and until then by the usual spacing of a gearbox.
class RatioGears {
public:
    void specs(int gears, float topMph, float limit) {
        gears = std::clamp(gears, 1, kMaxGears);
        const float top = (inRange(topMph, 5, 1000) ? topMph : kDefaultTopMph) / kMpsToMph;
        // The top gear passes the car's top speed a little below the limit.
        const float base = std::log(0.9f * (limit > 0 ? limit : kGearboxLimit) / top);
        if (gears == n_ && base == base_) return;
        n_ = gears, base_ = base;
        if (groups_.size() > static_cast<size_t>(n_)) groups_.clear();
        fit();
    }
    void stopped() { shown_ = 1, waited_ = 0; }  // it pulls away in first
    void jumped() { steadyFor_ = waited_ = 0, last_ = NAN; }
    int gear() const { return shown_; }  // 0: nothing to go by yet
    size_t groups() const { return static_cast<size_t>(std::count_if(groups_.begin(), groups_.end(), [](const Group& g) { return g.seconds >= kEnough; })); }
    float ratio(int gear) const { return std::exp(table_[static_cast<size_t>(std::clamp(gear, 1, n_))]); }

    // straight: moving along its nose. Sliding, the wheels' speed isn't the car's.
    void update(double dt, float rpm, float mps, bool straight) {
        if (n_ == 0 || !(dt > 0) || dt > 0.2 || !straight || !inRange(rpm, 1000, 20000) || !inRange(mps, 1.5, 300)) return jumped();
        const float x = std::log(rpm / mps);
        const bool sweeping = !std::isfinite(last_) || std::fabs(x - last_) > 1.5f * static_cast<float>(dt);
        last_ = x;
        // Steady for a third of a second: no shift, no spinning wheels, no slipping clutch. And not gathering speed: under
        // power the revs run up to 16% above the gear's own ratio, which would look like one gear more.
        if (std::fabs(x - steadyAt_) > 0.015f || steadyFor_ == 0) steadyAt_ = x, steadyFor_ = 0, steadySpeed_ = mps;
        steadyFor_ += dt;
        if (steadyFor_ > 0.35 && mps > 3 && mps - steadySpeed_ < 0.3 * steadyFor_) learn(x, dt);
        if (sweeping) waited_ = 0;
        else show(x, dt);
    }

private:
    struct Group {
        float at;  // ln(rpm / speed)
        double seconds;
    };
    static constexpr double kEnough = 0.4;

    // The usual gearbox: the gap between gears shrinks towards the top. First to top is 4.5 with seven gears.
    float usual(int gear) const {
        constexpr float at[] = {1, 0.679f, 0.503f, 0.340f, 0.199f, 0.082f, 0};  // measured on the first car driven
        if (n_ < 2) return 0;
        const float t = 6 * static_cast<float>(gear - 1) / static_cast<float>(n_ - 1);
        const int i = std::min(5, static_cast<int>(t));
        return std::log(1 + 0.5f * static_cast<float>(n_)) * (at[i] + (at[i + 1] - at[i]) * (t - static_cast<float>(i)));
    }
    void learn(float x, double dt) {
        size_t closest = groups_.size();
        for (size_t i = 0; i < groups_.size(); i++)
            if (std::fabs(groups_[i].at - x) < 0.08f && (closest == groups_.size() || std::fabs(groups_[i].at - x) < std::fabs(groups_[closest].at - x))) closest = i;
        if (closest == groups_.size()) {
            if (groups_.size() == static_cast<size_t>(n_)) {  // one too many: the least seen was no gear
                const auto least = std::min_element(groups_.begin(), groups_.end(), [](const Group& a, const Group& b) { return a.seconds < b.seconds; });
                if (least->seconds > 1.5) return;
                groups_.erase(least);
                fit();
            }
            groups_.push_back({x, dt});
            return;
        }
        Group& g = groups_[closest];
        const double before = g.seconds;
        g.seconds += dt;
        // Slip only ever adds revs, so a lower reading is the truer one.
        g.at += (x - g.at) * static_cast<float>(std::min(1.0, dt / (x < g.at ? 0.5 : std::min(g.seconds, 20.0))));
        if (before < kEnough && g.seconds >= kEnough) return fit();  // sorts the groups: g is another one now
        for (size_t gear = 1; gear <= static_cast<size_t>(n_); gear++)
            if (from_[gear] == static_cast<int>(closest) && g.seconds >= kEnough) table_[gear] = g.at;
    }
    // THE NUMBERING: which gear each group is. Nothing else decides it. To correct it, change what it starts from: base_
    // (the top gear's ratio, from the car's top speed and rev limit) and usual() (how far apart the gears are).
    // It takes the rising choice that fits the usual spacing best, moved as a whole. With all the gears seen, as many groups
    // as gears, there is only one choice. With few seen it leans on base_, and can be a gear off in an unusual car.
    void fit() {
        std::sort(groups_.begin(), groups_.end(), [](const Group& a, const Group& b) { return a.at > b.at; });
        std::vector<int> seen;
        for (size_t i = 0; i < groups_.size(); i++)
            if (groups_[i].seconds >= kEnough) seen.push_back(static_cast<int>(i));
        const int m = static_cast<int>(seen.size());
        float bestCost = 1e9f, bestMove = 0;
        unsigned best = 0;
        for (unsigned pick = 0; pick < 1u << n_; pick++) {
            float sum = 0, squares = 0;
            int i = 0;
            for (int gear = 1; gear <= n_; gear++)
                if (pick >> (gear - 1) & 1) {
                    if (i == m) { i = m + 1; break; }
                    const float d = groups_[static_cast<size_t>(seen[static_cast<size_t>(i++)])].at - base_ - usual(gear);
                    sum += d, squares += d * d;
                }
            if (i != m) continue;
            constexpr float kSpacing = 0.08f, kMove = 0.25f;  // how far a real gearbox strays from the usual one
            const float move = sum / (static_cast<float>(m) + kSpacing * kSpacing / (kMove * kMove));
            const float cost = (squares - 2 * move * sum + static_cast<float>(m) * move * move) / (kSpacing * kSpacing) + move * move / (kMove * kMove);
            if (cost < bestCost) bestCost = cost, bestMove = move, best = pick;
        }
        int i = 0;
        for (int gear = 1; gear <= n_; gear++) {
            const size_t g = static_cast<size_t>(gear);
            from_[g] = best >> (gear - 1) & 1 ? seen[static_cast<size_t>(i++)] : -1;
            table_[g] = from_[g] >= 0 ? groups_[static_cast<size_t>(from_[g])].at : base_ + usual(gear) + bestMove;
        }
    }
    // Under power the revs run up to 16% above the gear's own ratio, and hardly ever below it.
    float away(int gear, float x) const {
        const float d = x - table_[static_cast<size_t>(gear)];
        return d > 0 ? 0.7f * d : -1.4f * d;
    }
    // The nearest gear, once it is clearly the nearest for an eighth of a second. In between, the last one stays.
    void show(float x, double dt) {
        int closest = 1;
        for (int gear = 2; gear <= n_; gear++)
            if (away(gear, x) < away(closest, x)) closest = gear;
        const float d = away(closest, x);
        float other = 1e9f;
        for (int gear = 1; gear <= n_; gear++)
            if (gear != closest) other = std::min(other, away(gear, x));
        const bool past = (closest == 1 && x > table_[1]) || (closest == n_ && x < table_[static_cast<size_t>(n_)]);
        if (!past && d > 0.4f * (d + other)) waited_ = 0;
        else if (closest != next_) next_ = closest, waited_ = 0;
        else if ((waited_ += dt) >= 0.12) shown_ = closest;
    }

    int n_ = 0, shown_ = 0, next_ = 0;
    float base_ = 0, last_ = NAN, steadyAt_ = 0, steadySpeed_ = 0;
    double steadyFor_ = 0, waited_ = 0;
    std::vector<Group> groups_;
    std::array<float, kMaxGears + 1> table_{};
    std::array<int, kMaxGears + 1> from_{};  // the group a gear comes from, or -1: the usual spacing
};

// ---------- Nitrous ----------
// Only used where the game's own level can't be read (gamemem.h). Assumed: the tank is full the first time you get in, and the constants at the
// top. How long a tank lasts is corrected, up or down, by what the game does:
//   - it stopped firing by itself: it's empty. If it was full before, that is how long a tank lasts.
//   - it fired for longer than a tank was thought to last.
// It takes two such bursts that agree within 15%: one odd burst changes nothing.
class Nitrous {
public:
    static constexpr float kBurnMin = 1.5f, kBurnMax = 60;
    void know(float burnSeconds) {
        if (inRange(burnSeconds, kBurnMin, kBurnMax)) burn_ = burnSeconds, learnt_ = true;
    }
    void forget() { burn_ = kNitrousSeconds, last_ = 0, learnt_ = false; }  // what it learnt; the level stays
    float burnSeconds() const { return learnt_ ? static_cast<float>(burn_) : 0; }  // 0: not learnt
    float level() const { return static_cast<float>(level_); }
    void hear(float percent) { level_ = std::clamp(static_cast<double>(percent), 0.0, 100.0); }  // the game's own

    // TRUE when it learnt how long a tank lasts.
    bool update(double dt, bool fitted, bool firing) {
        if (!fitted) return false;
        bool taught = false;
        if (firing) {
            if (!firing_) burst_ = 0, wasFull_ = level_ >= 99.5, counted_ = false;
            burst_ += dt, since_ = 0;
            level_ = std::max(0.0, level_ - 100 * dt / burn_);
        } else {
            since_ += dt;
            if (firing_ && burst_ > 1.1 * burn_) taught = count();
            if (since_ > kNitrousPause) level_ = std::min(100.0, level_ + kNitrousRefillPerSecond * dt);
        }
        firing_ = firing;
        return taught;
    }
    // It stopped a moment ago, and not because the player let go: it was empty then.
    bool ranOut() {
        level_ = kNitrousRefillPerSecond * std::max(0.0, since_ - kNitrousPause);
        return wasFull_ && count();
    }

private:
    bool count() {
        if (counted_ || !inRange(burst_, kBurnMin, kBurnMax)) return false;
        counted_ = true;
        const double before = std::exchange(last_, burst_);
        if (std::fabs(before - burst_) > 0.15 * burst_) return false;
        burn_ = (before + burst_) / 2, learnt_ = true;
        return true;
    }
    double level_ = 100, since_ = 0, burst_ = 0, burn_ = kNitrousSeconds, last_ = 0;
    bool firing_ = false, wasFull_ = false, learnt_ = false, counted_ = false;
};

// Did the nitrous stop by itself, or did the player let go? The game's button for it isn't known, so: everything held
// down when it began must still be down a moment after it ended, and one of those must have been pressed just before it
// began. If the button isn't among them, or it isn't held (a press for a whole burst), it never says yes.
class LetGo {
public:
    using Down = std::array<uint32_t, 9>;  // a bit a key (256), then the pad's buttons
    // TRUE once, when it ran out. calm: nothing else explains it (still driving, no crash, engine on).
    bool update(double dt, bool firing, const Down& down, bool calm) {
        for (size_t i = 0; i < down.size(); i++) {
            for (uint32_t pressed = down[i] & ~before_[i]; pressed; pressed &= pressed - 1) {
                uint32_t bit = 0;
                while (!(pressed >> bit & 1)) bit++;
                fresh_[i * 32 + bit] = 0.3;
            }
        }
        if (firing && !firing_) {
            held_ = down, sure_ = false;
            for (size_t k = 0; k < fresh_.size(); k++) sure_ = sure_ || (fresh_[k] > 0 && (down[k / 32] >> (k % 32) & 1));
            ended_ = -1;
        }
        for (size_t i = 0; i < down.size(); i++) sure_ = sure_ && (held_[i] & ~down[i]) == 0;
        sure_ = sure_ && calm;
        if (!firing && firing_) ended_ = 0;
        for (double& f : fresh_) f -= dt;
        firing_ = firing, before_ = down;
        if (ended_ < 0 || firing) return false;
        if ((ended_ += dt) < 0.2) return false;
        ended_ = -1;
        return sure_;
    }

private:
    Down before_{}, held_{};
    std::array<double, 288> fresh_{};
    double ended_ = -1;
    bool firing_ = false, sure_ = false;
};

// ---------- Remembering cars ----------
// How far the numbers read from the game's memory can be believed, by the game's own answers about the same car.
class MemoryTrust {
public:
    // gear: the memory's. forward: m/s along the nose.
    void gear(double dt, int gear, float forward) {
        const bool against = (gear < 0 && forward > 3) || (gear > 0 && forward < -3);
        wrong_ = std::clamp(wrong_ + (against ? dt : -dt), 0.0, 4.0);
        if (wrong_ >= 3) bad_ = true;  // longer than a spin
        if (wrong_ <= 0) bad_ = false;
    }
    bool gearGood() const { return !bad_; }
    // rpm: the memory's. told: the function's, while it's believed.
    void revs(double dt, float rpm, float told) {
        if (rpm < 500 || told < 500) return;
        const float off = std::fabs(rpm - told) / told;
        off_ += (off - off_) * static_cast<float>(1 - std::exp(-dt / 0.7));
        seen_ += dt;
        apart_ = off_ > 0.15f ? apart_ + dt : 0;
        if (seen_ >= 1 && off_ < 0.08f) agree_ = true;
        if (apart_ >= 3) agree_ = false;  // once believed, a moment apart doesn't move the dial's scale
    }
    bool revsAgree() const { return agree_; }

private:
    double wrong_ = 0, seen_ = 0, apart_ = 0;
    bool bad_ = false, agree_ = false;
    float off_ = 0.3f;
};
// The limit the dial is made for: the engine's own, unless it doesn't fit what the car was seen to do.
inline float limitFrom(float learnt, float engine, bool agree) {
    if (!agree || !inRange(engine, kLimitMin, kLimitMax)) return learnt;
    return learnt > 0 && std::fabs(engine - learnt) > 0.1f * learnt ? learnt : engine;
}

struct CarFacts {
    float limit = 0, burn = 0;  // 0: not known
};

// By model, the newest last. cars.txt: "0x0123456789ABCDEF = 5700, 8.2".
class CarBook {
public:
    static constexpr size_t kMost = 200;
    CarFacts find(uint64_t model) const {
        for (const auto& c : cars_)
            if (model && c.first == model) return c.second;
        return {};
    }
    void put(uint64_t model, CarFacts facts) {
        if (!model || (facts.limit <= 0 && facts.burn <= 0)) return;
        cars_.erase(std::remove_if(cars_.begin(), cars_.end(), [&](const auto& c) { return c.first == model; }), cars_.end());
        if (cars_.size() == kMost) cars_.erase(cars_.begin());
        cars_.push_back({model, facts});
    }
    void clear() { cars_.clear(); }
    size_t size() const { return cars_.size(); }

    void parse(std::string_view text) {
        cars_.clear();
        eachSetting(text, [&](std::string_view key, std::string_view value) {
            uint64_t model = 0;
            if (key.size() != 18 || key.substr(0, 2) != "0x") return;
            const auto r = std::from_chars(key.data() + 2, key.data() + 18, model, 16);
            const size_t comma = value.find(',');
            double limit = 0, burn = 0;
            if (r.ec != std::errc{} || r.ptr != key.data() + 18 || comma == std::string_view::npos ||
                !parseNumber(value.substr(0, comma), limit) || !parseNumber(value.substr(comma + 1), burn)) return;
            put(model, {inRange(limit, kLimitMin, kLimitMax) ? static_cast<float>(limit) : 0,
                        inRange(burn, Nitrous::kBurnMin, Nitrous::kBurnMax) ? static_cast<float>(burn) : 0});
        });
    }
    std::string text() const {
        std::string s = "; What the speedometer learnt about each car: rev limit, and seconds a nitrous tank lasts (0: not known).\r\n";
        for (const auto& [model, f] : cars_) {
            char line[80];
            snprintf(line, sizeof line, "0x%016llX=%.0f, %.1f\r\n", static_cast<unsigned long long>(model), f.limit, f.burn);
            s += line;
        }
        return s;
    }

private:
    std::vector<std::pair<uint64_t, CarFacts>> cars_;
};

// One vehicle of this session: getting back into it finds everything as it was left.
struct Car {
    uint64_t a = 0, b = 0, model = 0;
    LimitLearner limit;
    Reach reach;
    RatioGears ratios;
    Nitrous nitrous;
};

class Garage {
public:
    Car& now() { return cars_.front(); }  // the one being used
    const Car& now() const { return cars_.front(); }
    void enter(uint64_t a, uint64_t b, uint64_t model, const CarFacts& known) {
        const auto same = std::find_if(cars_.begin(), cars_.end(), [&](const Car& c) { return c.a == a && c.b == b && (c.model == model || !c.model || !model); });
        if (same != cars_.end()) {
            std::rotate(cars_.begin(), same, same + 1);
        } else {
            Car fresh;
            for (const Car& c : cars_)
                if (model && c.model == model) { fresh.ratios = c.ratios; break; }  // another of the same model
            cars_.insert(cars_.begin(), fresh);
            if (cars_.size() > 16) cars_.pop_back();
        }
        Car& c = now();
        c.a = a, c.b = b;
        if (model) c.model = model;
        if (known.limit > c.limit.limit()) c.limit.know(known.limit);
        c.nitrous.know(known.burn);
        c.ratios.jumped();
    }

    void forget() {
        for (Car& c : cars_) c.limit = LimitLearner(), c.reach = Reach(), c.ratios = RatioGears(), c.nitrous.forget();
    }

private:
    std::vector<Car> cars_{1};
};

}  // namespace sp
