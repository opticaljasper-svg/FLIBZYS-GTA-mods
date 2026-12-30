// What a frame of the mod costs the game, by parts, for the log: a line after half a minute in a vehicle, then every five minutes.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace sp {

class Cost {
public:
    enum Part { Keys, Game, Memory, Rest, Parts };
    void begin() { last_ = start_ = ticks(); }
    void end(Part part) {  // what came since the last end belongs to it
        const long long now = ticks();
        sums_[part] += now - last_, last_ = now;
    }
    // TRUE: line has something for the log.
    bool frame(double dt, bool counts, std::string& line) {
        end(Rest);
        if (!counts) return clear(), false;
        frames_++, seconds_ += std::min(dt, 0.25), worst_ = std::max(worst_, last_ - start_);
        if (seconds_ < due_ || lines_ >= 12) return false;
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        const double ms = 1000.0 / static_cast<double>(f.QuadPart), mean = ms / frames_;
        char text[200];
        const auto part = [&](Part p) { return mean * static_cast<double>(sums_[p]); };
        snprintf(text, sizeof text, "a frame of this mod takes %.3f ms (keys %.3f, the game's functions %.3f, its memory %.3f, the rest %.3f), %.2f at most, over %d frames",
                 part(Keys) + part(Game) + part(Memory) + part(Rest), part(Keys), part(Game), part(Memory), part(Rest), ms * static_cast<double>(worst_), frames_);
        line = text, lines_++, due_ = 300;
        clear();
        return true;
    }

private:
    static long long ticks() {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return t.QuadPart;
    }
    void clear() { std::fill(std::begin(sums_), std::end(sums_), 0), frames_ = 0, seconds_ = 0, worst_ = 0; }
    long long sums_[Parts] = {}, last_ = 0, start_ = 0, worst_ = 0;
    int frames_ = 0, lines_ = 0;
    double seconds_ = 0, due_ = 30;
};
extern Cost cost;  // on the script loop's thread only

}  // namespace sp
