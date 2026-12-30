// Every car's own distance. A car is known by its plate and its model. The first time it gets a made-up one that suits its
// age; registered as the player's, it starts again from nothing. Kept in mileage.txt.
// Boats and aircraft count hours instead: for them every "metres" here is seconds.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
#include "logic.h"

namespace sp {

// What the game says about the car the player is in.
struct CarNow {
    bool known = false;   // FALSE: the game's memory can't be read, or no car
    uint32_t id = 0;      // this very car, as long as it exists
    uint64_t model = 0;
    std::string plate;    // 8 characters, or "" (not there yet, or it has none)
    bool owned = false, stolen = false;  // driving off in a street car sets both; registering it clears "stolen"
    int year = 0;         // the model's, 0: not known
    int type = 0;         // what it is, as the game counts them (kindOf); -1: not known
    bool army = false;    // a military one
};

constexpr int kThisYear = 2025;  // the newest models in the game are from 2024

constexpr bool byHours(int type) { return isCraft(kindOf(type)); }

// Supercars, by model: the game's own category, and the older ones people keep the same way ('95 Cheetah, Infernus Classic, Itali RSX)
constexpr bool isSupercar(uint64_t model) {
    for (const uint64_t one : {0x9132B1FA6B156C7Cull, 0x53A3F4AE497E0C3Bull, 0xC5DFEB180225A12Aull, 0x98616824B640027Aull, 0xB6D4DCD1E5ACCBE0ull, 0xE2DB600C92AC9F01ull,  // emerus furia tempesta thrax vitello zorrusso
                               0xA7F6AF9F0637077Cull, 0xFC18EF4CCE88602Dull, 0x541613F9417C82BAull})  // cheetah2 italirsx infernus2
        if (one == model) return true;
    return false;
}
enum class Spared { No, Army, Super };  // kept off the road most of the time

// A likely distance for a car that old, or a likely time in seconds for a boat or an aircraft. The same seed always gives the same one.
inline double likelyMetres(int year, uint64_t seed, int type = 0, Spared spared = Spared::No) {
    const auto next = [&seed] {  // splitmix64, 0 to 1
        uint64_t z = seed += 0x9E3779B97F4A7C15ull;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull, z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return static_cast<double>((z ^ (z >> 31)) >> 11) / 9007199254740992.0;
    };
    const bool sane = year >= 1900 && year <= kThisYear + 2;
    const double age = sane ? std::max(0, kThisYear - year) : 3 + 12 * next();
    const Kind kind = kindOf(type);
    if (byHours(type)) {
        // A boat out on weekends does 40 hours a year; a small plane 180, a working helicopter 280; less and less as they get old
        struct { double year, later; } use = kind == Kind::Boat ? decltype(use){40, 14} : kind == Kind::Plane ? decltype(use){180, 90} : decltype(use){280, 110};
        if (spared == Spared::Army) use.year *= 0.4, use.later *= 0.3;
        const double hours = use.year * std::clamp(age, 0.3, 10.0) + use.later * std::clamp(age - 10, 0.0, 30.0);
        return (hours * (0.55 + 0.45 * (next() + next())) + next()) * 3600;
    }
    if (spared != Spared::No && kind == Kind::Car) {  // parked at the base, or in the garage for the weekend: few at any age
        const bool super = spared == Spared::Super;
        const double miles = (super ? 1300 : 800) * std::clamp(age, 0.3, 10.0) + (super ? 500 : 250) * std::clamp(age - 10, 0.0, 30.0);
        return (miles * (0.4 + 0.6 * (next() + next())) + next()) * kMetresPerMile;
    }
    if (kind == Kind::Bike || byHand(kind)) {
        // Ridden far less than cars: most are under 50,000 miles, a few have been across the country, hardly any is over 100,000
        double miles = 2700 * std::clamp(age, 0.1, 10.0) + 700 * std::clamp(age - 10, 0.0, 14.0) + 80 * std::clamp(age - 24, 0.0, 60.0);
        miles *= 0.35 + 0.65 * (next() + next());
        if (next() < 0.10) miles *= 1.7;
        if (byHand(kind)) miles /= kind == Kind::Canoe ? 60 : 15;  // by their own legs, or arms
        return (miles + next()) * kMetresPerMile;
    }
    // Driven a lot when new, less and less later on
    const double usual = 11500 * std::min(age, 10.0) + 5000 * std::clamp(age - 10, 0.0, 12.0) + 700 * std::clamp(age - 22, 0.0, 60.0);
    const double miles = age < 1 ? 60 + 7000 * next() * next() : usual * (0.55 + 0.45 * (next() + next()));
    return (miles + next()) * kMetresPerMile;
}

class Mileage {
public:
    enum class Did { Nothing, Met, Known, Registered, NewPlate };

    // Every reading while in a car.
    Did update(double dt, const CarNow& c) {
        if (!c.known) {
            if ((lost_ += dt) > 3) has_ = false, id_ = 0;
            return Did::Nothing;
        }
        lost_ = 0;
        if (c.id != id_) {
            id_ = c.id, has_ = false, waited_ = 0, legalFor_ = 0, last_ = CarNow();
            own_ = c.owned && !c.stolen;  // already so before the player drives it: it is the player's
        }
        waited_ += dt;
        const bool same = c.model == last_.model && c.plate == last_.plate;  // twice the same: not read half way
        legalFor_ = c.owned && !c.stolen ? legalFor_ + 1 : 0;
        last_ = c;
        own_ = own_ || (!has_ && legalFor_ > 0);  // the marks may come a reading late
        if (!same) return Did::Nothing;
        Did did = Did::Nothing;
        if (const bool full = !c.plate.empty() && c.model; !has_) {
            if (!full && waited_ < 3) return did;  // the plate comes a moment after the car
            did = use(c);
        } else if (full && name(c) != cars_.front().name) {
            did = use(c);
        }
        Car& car = cars_.front();
        if (c.owned && c.stolen && car.whose == Street) car.whose = Stolen, changed_ = true;
        if (legalFor_ >= 2 && car.whose == Stolen) {  // it was stolen and isn't any more: a shop registered it
            own_ = changed_ = true;
            const std::string now = name(c);  // without a plate it has another name from now on
            cars_.erase(std::remove_if(cars_.begin() + 1, cars_.end(), [&](const Car& other) { return other.name == now; }), cars_.end());
            cars_.front().name = now, cars_.front().metres = 0, cars_.front().whose = Mine;
            did = Did::Registered;
        }
        return did;
    }
    bool lost() const { return lost_ > 3; }  // the game's memory doesn't tell which car this is
    bool has() const { return has_; }
    double metres() const { return has_ ? cars_.front().metres : 0; }
    const std::string& name() const { static const std::string none; return has_ ? cars_.front().name : none; }
    void add(double metres) {
        if (has_) cars_.front().metres += metres, grown_ += metres;
    }
    bool hours() const { return has_ && cars_.front().how == Hours; }  // it counts seconds, not metres

    // mileage.txt, the last one used first
    void parse(std::string_view text) {
        *this = Mileage();
        eachSetting(text, [&](std::string_view key, std::string_view value) {
            How how = Before;
            if (value.size() > 2 && value[value.size() - 2] == ',' && (value.back() == Hours || value.back() == Ridden || value.back() == Few)) how = static_cast<How>(value.back()), value.remove_suffix(2);
            const size_t comma = value.find(',');
            double metres = 0, whose = 0;
            if (key.size() != kName || comma == value.npos || !parseNumber(value.substr(0, comma), metres) || !parseNumber(value.substr(comma + 1), whose)) return;
            if (inRange(metres, 0, 1e10) && cars_.size() < kMost && find(key) == cars_.end()) cars_.push_back(Car{std::string(key), metres, whose == 1 ? Mine : whose == 2 ? Stolen : Street, 0, how});
        });
    }
    bool empty() const { return cars_.empty(); }
    std::string text() const {
        std::string s = "; Every car's distance in metres, by its plate and model, then 1: the player's, 2: stolen, 0: neither. With an h: seconds, of a boat or an aircraft. With a b: a motorcycle. With an m: military or a supercar.\r\n";
        for (const Car& c : cars_) {
            if (c.name.size() != kName) continue;  // no plate: it can't be told from another later
            char line[64];
            const char how[] = {',', static_cast<char>(c.how), 0};
            snprintf(line, sizeof line, "%s=%.1f,%d%s\r\n", c.name.c_str(), c.metres, static_cast<int>(c.whose), c.how == Before ? "" : how);
            s += line;
        }
        return s;
    }
    bool needsSaving(double most) const { return changed_ || grown_ > most; }
    void saved() { changed_ = false, grown_ = 0; }

private:
    enum Whose { Street, Mine, Stolen };  // as in the file. Stolen: the player drove off in it
    enum How : char { Before = 0, Hours = 'h', Ridden = 'b', Few = 'm' };  // Before: a car, or something else from an older version, when all were as cars
    static Spared sparedOf(const CarNow& c) { return c.army ? Spared::Army : isSupercar(c.model) ? Spared::Super : Spared::No; }
    static How howOf(const CarNow& c) { const int type = c.type; return byHours(type) ? Hours : type >= 0 && sparedOf(c) != Spared::No ? Few : kindOf(type) == Kind::Bike || byHand(kindOf(type)) ? Ridden : Before; }
    struct Car {
        std::string name;
        double metres = 0;
        Whose whose = Street;
        uint32_t id = 0;  // which car in the game it is; this session's only
        How how = Before;
        uint64_t model = 0;  // this session's only, like the id
    };
    static constexpr size_t kName = 8 + 1 + 16, kMost = 1000;

    std::vector<Car>::iterator find(std::string_view name) {
        return std::find_if(cars_.begin(), cars_.end(), [&](const Car& c) { return c.name == name; });
    }
    std::string name(const CarNow& c) const {
        char out[48];
        std::string plate = c.plate;
        std::replace(plate.begin(), plate.end(), ' ', '_');
        if (plate.empty() && own_) plate = "MY_PLAIN";  // the player's, without a plate: a boat, a bicycle
        if (plate.empty()) snprintf(out, sizeof out, "car %08X %016llX", c.id, static_cast<unsigned long long>(c.model));  // never as long as one with a plate
        else snprintf(out, sizeof out, "%s-%016llX", plate.c_str(), static_cast<unsigned long long>(c.model));
        return out;
    }
    Did use(const CarNow& c) {
        const std::string now = name(c);
        uint64_t seed = 0xCBF29CE484222325ull;
        for (const char ch : now) seed = (seed ^ static_cast<unsigned char>(ch)) * 0x100000001B3ull;
        Did did = Did::Known;
        auto at = find(now);
        if (at == cars_.end()) {  // another plate on the same car: the distance goes with the car
            did = Did::NewPlate;
            at = std::find_if(cars_.begin(), cars_.end(), [&](const Car& car) { return car.id == c.id && (!car.model || car.model == c.model) && (  // the game gives the numbers out again
                                                                                         car.name.size() != kName || car.name.substr(9) == now.substr(std::min<size_t>(9, now.size()))); });
        }
        if (at != cars_.end()) {
            std::rotate(cars_.begin(), at, at + 1);
        } else {
            did = Did::Met;
            cars_.insert(cars_.begin(), Car{now, own_ ? 0 : likelyMetres(c.year, seed, c.type, sparedOf(c)), own_ ? Mine : Street, 0, howOf(c)});
            if (cars_.size() > kMost) {  // the oldest that isn't the player's goes
                const auto out = std::find_if(cars_.rbegin(), cars_.rend() - 1, [](const Car& car) { return car.whose != Mine; });
                cars_.erase(out == cars_.rend() - 1 ? cars_.end() - 1 : out.base() - 1);
            }
        }
        Car& car = cars_.front();
        if (car.how == Hours && kindOf(c.type) == Kind::Canoe) car.how = Before, car.metres = 0;  // until 2.6 these had hours, as boats: a distance from now on, from nothing if the player's, made up below if not
        if (const How how = howOf(c); car.how == Before && how != Before) {  // never back, as that may only be a missed reading. From before, with a car's distance: what the player did stays, the rest is made up again
            if (car.whose != Mine) car.metres = likelyMetres(c.year, seed, c.type, sparedOf(c));
            else if (how == Hours) car.metres /= kindOf(c.type) == Kind::Boat ? 12 : 50;  // about as fast as they go, in m/s
            car.how = how;
        }
        car.name = now, car.id = c.id, car.model = c.model;
        has_ = changed_ = true;
        return did;
    }

    std::vector<Car> cars_;  // the one in use first
    uint32_t id_ = 0;
    bool has_ = false, own_ = false, changed_ = false;
    int legalFor_ = 0;
    double waited_ = 0, lost_ = 0, grown_ = 0;
    CarNow last_;
};

}  // namespace sp
