// Where the car shops are: the mod shops and every Pay 'n' Spray. The positions come from the "AUTO SHOPS" page of VODKA's own menu
// (vise-menu.asi, 2026-12-22); Lowballers and Rideout agree with Kerosene's list to within 4 m. z 0: not known.
#pragma once
#include <cmath>
#include "logic.h"

namespace sp {

struct Shop {
    const char* name;
    float x, y, z;
};
constexpr Shop kShops[] = {
    {"Capri Classic", -6633.1f, -133.9f, 7.0f},
    {"Coastal Auto Care", -3092.3f, -6616.1f, 2.4f},
    {"Euroform Automotive", -1151.4f, -126.5f, 3.5f},
    {"Ledford Motorcycle Workshop", -5520.9f, 6951.8f, 6.0f},
    {"Lowballers Customs", -2243.8f, 287.4f, 4.7f},
    {"Mud Club Auto Repair", -3959.2f, 5004.6f, 18.4f},
    {"One-Eyed Willie's Auto Shop", -1850.2f, 5649.4f, 28.7f},
    {"Pay 'n' Spray - Ambrosia", -2703.9f, 4013.3f, 24.8f},
    {"Pay 'n' Spray - Balsero", -1828.9f, 357.1f, 3.4f},
    {"Pay 'n' Spray - Downtown", -632.4f, -252.9f, 3.0f},
    {"Pay 'n' Spray - Grassrivers", -6302.8f, -665.8f, 8.6f},
    {"Pay 'n' Spray - Grayson", -5746.9f, 6637.1f, 14.7f},
    {"Pay 'n' Spray - Hamlet", -2965.9f, -3442.3f, 9.0f},
    {"Pay 'n' Spray - Key Lento", -2479.0f, -6044.7f, 3.1f},
    {"Pay 'n' Spray - La Perle", -1134.3f, 1208.3f, 6.7f},
    {"Pay 'n' Spray - Millport", -1077.5f, 6522.1f, 28.7f},
    {"Pay 'n' Spray - Ocean Beach", 1823.7f, 917.3f, 3.9f},
    {"Pay 'n' Spray - Port Gellhorn", -6584.7f, 3905.2f, 0.0f},
    {"Pay 'n' Spray - Salton", -1572.7f, -1630.2f, 3.7f},
    {"Pay 'n' Spray - Southwind", -6428.3f, -6280.7f, 3.2f},
    {"Pay 'n' Spray - Stockyard", -443.7f, 1766.1f, 3.1f},
    {"Pay 'n' Spray - Waning Sands", 313.1f, 3752.3f, 10.0f},
    {"Pay 'n' Spray - Washington Beach", 1488.3f, 2146.1f, 5.5f},
    {"Pay 'n' Spray - Watson Bay", -4980.5f, -3443.7f, 4.5f},
    {"Pay 'n' Spray - Waxman Island", 135.0f, 289.9f, 2.9f},
    {"Pay 'n' Spray - West Vice-Dale County", -4206.4f, -264.9f, 11.1f},
    {"Rideout Customs", -872.3f, 975.0f, 4.8f},
    {"Stockyard Speedshop", -250.4f, 1957.7f, 3.5f},
    {"Vice Auto Customs", -1611.9f, 390.0f, 6.8f},
    {"Vice Vinyl", -398.7f, 1686.5f, 10.3f},
    {"Wasteland Off-Road", -6291.9f, 4226.6f, 24.0f},
    {"Whisler Motorsport", -6407.6f, 2615.1f, 17.1f},
};

// Is the car in one of them? Inside the building, or rolling slowly right at the spot, for the ones the game doesn't count as a building.
// Driving past doesn't count.
class ShopWatch {
public:
    static constexpr float kAsk = 150;     // from here on the building is asked for: the way there shows that "none" is an answer it gives
    static constexpr float kInside = 45, kAt = 12, kLeave = 18, kSlow = 5;  // metres, and m/s

    static const Shop* nearest(float x, float y, float z, float& metres) {
        const Shop* best = nullptr;
        metres = 1e9f;
        for (const Shop& s : kShops) {
            const float d = std::hypot(x - s.x, y - s.y);
            if (d < metres && (s.z == 0 || std::fabs(z - s.z) < 15)) best = &s, metres = d;
        }
        return best;
    }
    // building: the game's number for the one the car is in, 0 or less for none.
    bool update(const Shop* shop, float metres, float speed, int building) {
        if (!shop) return in_ = false;
        if (building <= 0) outsideSeen_ = true;
        const bool inside = building > 0 && outsideSeen_ && metres < kInside;
        const bool at = metres < kAt && speed < kSlow;
        return in_ = inside || at || (in_ && metres < kLeave && speed < 2 * kSlow);
    }

private:
    bool in_ = false, outsideSeen_ = false;
};

// Whether the player uses the shop, rather than being beside it: from its own camera as the car rolls in, through the menu, where the camera counts as the
// player's again, to its camera as the car rolls out (seen at Whisler Motorsport, 2026-12-29). Over when the car is away or the player drives.
class ShopVisit {
public:
    static constexpr float kDrives = 2;    // m/s
    static constexpr double kSeen = 0.2, kFor = 0.3, kAway = 0.5;  // seconds; SEEN: the camera is a turn late, so as a stunt camera ends it looks like the shop's
    bool update(double dt, bool inShop, bool camera, float speed, bool frozen) {
        dt = dt < 0.1 ? dt : 0.1;  // one slow frame decides nothing
        away_ = inShop ? 0 : away_ + dt;  // nor does one missed answer about the building
        seen_ = inShop && camera ? seen_ + dt : 0;
        if (seen_ > 0) return driven_ = 0, on_ = on_ || seen_ >= kSeen;
        driven_ = speed > kDrives && !frozen ? driven_ + dt : 0;
        return on_ = on_ && driven_ < kFor && away_ < kAway;
    }

private:
    bool on_ = false;
    double seen_ = 0, driven_ = 0, away_ = 0;
};

}  // namespace sp
