#include "page.h"

#include <climits>
#include <iterator>

namespace sp::page {
namespace {

// One number per row, and what that row shows now. item_set_* doesn't call back, so there is no loop.
struct NumberRow {
    KeroItem item = 0;
    int shown = 0;
};
NumberRow g_show, g_style, g_unit, g_opacity, g_anchor, g_x, g_y, g_scale, g_padShortcut, g_diagnostics, g_mine, g_kind, g_gauges[kGaugeKinds];
struct {
    KeroItem item = 0;
    uint32_t shown = 0;
} g_colors[ColorCount];

using Setter = int32_t(KEROSENE_CALL*)(void*, KeroItem, int32_t);
void put(NumberRow& row, int value, Setter set) {
    if (row.item && row.shown != value) set(app.menu->context, row.item, value);
    row.shown = value;
}

// Every row's way in. The row shows the player's value: remember it, so sync puts a clamped one back.
template <typename Change>
void changed(NumberRow& row, int32_t value, Change change) {
    enter([&] {
        if (!app.api) return;
        row.shown = value;
        change();
        sync();
    });
}

void KEROSENE_CALL onShow(void*, int32_t v) { changed(g_show, v, [v] { app.store.setShow(v != 0); }); }
void KEROSENE_CALL onStyle(void*, int32_t v) { const int was = g_style.shown; changed(g_style, v, [v, was]() mutable {
    if (!app.reading.inVehicle) app.store.leave();  // or it would change the vehicle the player got out of
    // One step along the list, or round its ends: on to the next that fits
    const int step = ((v - was) % kStyles + kStyles) % kStyles;
    if (v >= 0 && v < kStyles && (step == 1 || step == kStyles - 1))
        for (int i = 0; i < kStyles && !app.store.canShow(v); i++) v = (v + step) % kStyles;
    if (!app.store.setShown(v)) notify("Vice Speedometer: that style is not for this type of vehicle.");
}); }
// The rental scooter, bicycles, canoes and kayaks have their own and nothing to set, as in the panel.
bool rented() {
    if (!app.reading.inVehicle || !ownOnly(app.store.config().kind)) return false;
    notify(app.store.config().kind == Kind::Scooter ? "Vice Speedometer: the rental scooter always has its own." : "Vice Speedometer: this one always has its own.");
    return true;
}
void KEROSENE_CALL onKind(void*, int32_t v) {
    changed(g_kind, v, [v] {
        if (rented()) return;
        if (!app.reading.inVehicle || !app.store.setForKind(v != 0)) notify("Vice Speedometer: get in a vehicle first.");
    });
}
void KEROSENE_CALL inText(void*, char* out, uint32_t capacity) {
    if (capacity) out[0] = 0;
    enter([=] { const Config& c = app.store.config(); snprintf(out, capacity, "%s", (c.afoot || !app.reading.inVehicle ? "Nothing right now" : rideText(kOne[static_cast<int>(c.kind)])).c_str()); });
}
void KEROSENE_CALL onMine(void*, int32_t v) {
    changed(g_mine, v, [v] {
        if (rented()) return;
        if (!rideReady() || !app.store.canSetRide()) notify("Vice Speedometer: get in a vehicle first.");
        else if (!app.store.setForRide(v != 0)) notify("Vice Speedometer: no room for more vehicles of their own.");
    });
}
void KEROSENE_CALL onGauge(void* user, int32_t v) {
    const auto i = static_cast<size_t>(reinterpret_cast<intptr_t>(user));
    if (i < kGaugeKinds) changed(g_gauges[i], v, [i, v] { if (app.store.config().gauges() >> i & 1) app.store.setGaugeShown(1 << i, v != 0); });
}
void KEROSENE_CALL onUnit(void*, int32_t v) { changed(g_unit, v, [v] { app.store.setUnit(v == 1 ? Unit::Kph : Unit::Mph); }); }
void KEROSENE_CALL onOpacity(void*, int32_t v) { changed(g_opacity, v, [v] { app.store.setOpacity(v); }); }
void KEROSENE_CALL onAnchor(void*, int32_t v) { changed(g_anchor, v, [v] { app.store.setAnchor(static_cast<Anchor>(std::clamp(v, 0, 3))); }); }
void KEROSENE_CALL onX(void*, int32_t v) { changed(g_x, v, [v] { app.store.setX(v); }); }
void KEROSENE_CALL onY(void*, int32_t v) { changed(g_y, v, [v] { app.store.setY(v); }); }
void KEROSENE_CALL onScale(void*, int32_t v) { changed(g_scale, v, [v] { app.store.setScale(v); }); }
void KEROSENE_CALL onPadShortcut(void*, int32_t v) { changed(g_padShortcut, v, [v] { app.store.setPadShortcut(v != 0); }); }
void KEROSENE_CALL onOpen(void* pick) {
    enter([pick] {
        if (app.api) openFromPage(static_cast<Pick>(reinterpret_cast<intptr_t>(pick)));
    });
}
void KEROSENE_CALL onDefaultKeys(void*) {
    enter([] {
        if (!app.api) return;
        const bool key = setOpenKey(kDefaultKey, 0), pad = setOpenPad(kDefaultPad);
        notify(key && pad ? "Vice Speedometer: the default key and buttons are back."
                          : key ? "Vice Speedometer: the default buttons are taken. The key is back." : pad ? "Vice Speedometer: the End key is taken. The buttons are back."
                                                                                                    : "Vice Speedometer: the default key and buttons are taken. Nothing changed.");
    });
}
void KEROSENE_CALL onDiagnostics(void*, int32_t v) {
    changed(g_diagnostics, v, [v] {
        app.diagnostics = v != 0;
        if (app.diagnostics) logText(app.source.idReport().c_str());
    });
}
void KEROSENE_CALL onReset(void*) {
    enter([] {
        if (app.api) app.store.reset(), sync();
    });
}

void KEROSENE_CALL onForget(void*) {
    enter([] {
        if (app.api) forgetCars();
    });
}

void setTypedColor(int id, const char* text) {
    if (!app.api) return;
    uint32_t rgb = 0;
    if (text && parseHex(text, rgb)) app.store.setColor(id, rgb);
    else notify("Not a colour code. Example: #35F2FF");
    g_colors[id].shown = UINT_MAX;  // the row may show what was typed: write it again as #rrggbb
    sync();
}
void KEROSENE_CALL onColor(void* user, const char* text) {
    enter([user, text] { setTypedColor(static_cast<int>(reinterpret_cast<intptr_t>(user)), text); });
}

void KEROSENE_CALL keyText(void*, char* out, uint32_t capacity) {
    if (capacity) out[0] = 0;
    enter([=] {
        if (!app.api) return;
        readKeyNames();  // now: the player may have just picked up another pad
        const std::string names = openedWith();
        snprintf(out, capacity, "%s", names.empty() ? "Nothing yet: choose below" : names.c_str());
    });
}
void KEROSENE_CALL dataText(void*, char* out, uint32_t capacity) {
    if (capacity) out[0] = 0;
    enter([=] {
        if (!app.reading.inVehicle) snprintf(out, capacity, "Not in a vehicle");
        else snprintf(out, capacity, "RPM: %s, Gear: %s, Fuel: %s", app.rpmReal ? "game" : "estimated", app.gearReal ? "game" : "estimated", app.reading.fuelKnown ? "game" : app.view.fuelGuess ? "battery, estimated" : "not available");
    });
}
void KEROSENE_CALL nosText(void*, char* out, uint32_t capacity) {
    if (capacity) out[0] = 0;
    enter([=] {
        const Reading& r = app.reading;
        snprintf(out, capacity, "%s", !r.inVehicle || !r.nosKnown ? "Not available" : !r.nosFitted ? "Not fitted" : app.view.nosGuess ? "Estimated" : "From the game");
    });
}

}  // namespace

void sync() {
    if (!app.api || !app.menu) return;
    const KeroseneApiV1* k = app.menu;
    const Config& c = app.store.config();
    const Place p = app.store.place();
    put(g_show, c.show, k->item_set_toggle);
    put(g_style, static_cast<int>(c.look()), k->item_set_list);
    put(g_mine, app.store.hasRide(), k->item_set_toggle);
    put(g_kind, app.store.hasKind(), k->item_set_toggle);
    for (size_t i = 0; i < kGaugeKinds; i++) put(g_gauges[i], c.has(1 << i), k->item_set_toggle);
    put(g_unit, static_cast<int>(c.unit), k->item_set_list);
    put(g_opacity, opacityOf(c), k->item_set_int);
    put(g_anchor, static_cast<int>(c.anchor), k->item_set_list);
    put(g_x, p.x, k->item_set_int);
    put(g_y, p.y, k->item_set_int);
    put(g_scale, c.scale, k->item_set_int);
    put(g_padShortcut, c.padShortcut, k->item_set_toggle);
    put(g_diagnostics, app.diagnostics, k->item_set_toggle);
    for (int i = 0; i < ColorCount; i++) {
        const uint32_t rgb = c.colors[static_cast<size_t>(i)];
        if (g_colors[i].item && g_colors[i].shown != rgb) k->item_set_text(k->context, g_colors[i].item, hexText(rgb).c_str());
        g_colors[i].shown = rgb;
    }
}

bool create() {
    const KeroseneApiV1* k = app.menu;
    void* x = k->context;
    const Config& c = app.store.config();
    const Place p = app.store.place();
    const KeroMenu page = k->menu_create(x, MOD_NAME), colors = page ? k->menu_create(x, "Vice Speedometer Colors") : 0;
    if (!page) return false;

    static const char* const units[] = {"MPH", "KPH"};
    static const char* const anchors[] = {"Bottom Left", "Bottom Center", "Bottom Right", "Custom"};
    const int unit = static_cast<int>(c.unit), anchor = static_cast<int>(c.anchor);
    const auto pick = [](Pick p) { return reinterpret_cast<void*>(static_cast<intptr_t>(p)); };
    k->add_header(x, page, "Open Settings");
    k->add_info(x, page, "Opens With", "The key and the controller buttons that open and close the settings panel over the game.", keyText, nullptr);
    k->add_action(x, page, "Change Keyboard Key", "Close this menu, then press the new key. Esc: none.", onOpen, pick(Pick::Key));
    k->add_action(x, page, "Change Controller Combo", "Close this menu, then hold one button and press another.", onOpen, pick(Pick::Pad));
    k->add_action(x, page, "Restore Default Key and Combo", "End, and right stick click + d-pad left (RS or R3 + Left).", onDefaultKeys, nullptr);
    g_padShortcut = {k->add_toggle(x, page, "Controller Shortcut", "Off: no controller buttons open or close the panel. Your choice of buttons is kept.", c.padShortcut, onPadShortcut, nullptr), c.padShortcut};
    k->add_action(x, page, "Open Settings Panel", "Opens it once you close this menu.", onOpen, pick(Pick::None));
    k->add_header(x, page, "Dial");
    g_show = {k->add_toggle(x, page, "Show Speedometer", "Shows the dial while you're in a vehicle.", c.show, onShow, nullptr), c.show};
    if (app.toggleKey) k->add_hotkey_row(x, page, app.toggleKey);
    const int style = static_cast<int>(c.look());
    k->add_info(x, page, "You're In", "The type of vehicle. The styles below are about it.", inText, nullptr);
    g_style = {k->add_list(x, page, "Style", "The Digital Vice: the round dial. The Mechanical Vice: two gauges with needles, as in an old car. The Watch Vice: like a sports watch, with small dials inside. The Classic Vice: chrome and walnut, as in the late sixties. The Yacht Vice, The Pilot Vice and The Heli Vice: only in a boat, a plane and a helicopter. The Rental Vice and The Wide Rental Vice: only on the city's electric rental scooters, which have no others. The Superbike Vice, The Street Vice and The Track Vice: only on a motorcycle. The iFruit Vice: only on bicycles, canoes and kayaks, which have no other. Your default style, for every vehicle without its own; or that of the vehicle you're in or of its type, if one of the two below is on.", kStyleNames, kStyles, style, onStyle, nullptr), style};
    g_kind = {k->add_toggle(x, page, "Set for This Vehicle Type", "The style on the screen comes up by itself in every vehicle of this type: all cars, or all boats. Off: they have your default style.", app.store.hasKind(), onKind, nullptr), app.store.hasKind()};
    g_mine = {k->add_toggle(x, page, "Set for This Vehicle", "The style on the screen comes up by itself in every vehicle like this one. The others keep the usual style. Off: this one does too.", app.store.hasRide(), onMine, nullptr), app.store.hasRide()};
    static const char* const about[kGaugeKinds] = {"On the style in use now. The nitrous goes with it on The Mechanical Vice and The Classic Vice. The gear goes with it on The Mechanical Vice, and moves to the speedometer on The Classic Vice.",
                                                   "On the style in use now. On The Watch Vice the distance and the lamps are on this gauge, and go with it.", "On the style in use now. Off: it isn't drawn at all.", "On the style in use now. Only The Watch Vice and The Heli Vice have it, and in a helicopter The Digital Vice and The Mechanical Vice."};
    for (size_t i = 0; i < kGaugeKinds; i++)
        g_gauges[i] = {k->add_toggle(x, page, kGaugeNames[i], about[i], c.has(1 << i), onGauge, reinterpret_cast<void*>(static_cast<intptr_t>(i))), c.has(1 << i)};
    g_unit = {k->add_list(x, page, "Units", "Speed, and miles or kilometres. Boats and aircraft always have knots and hours.", units, 2, unit, onUnit, nullptr), unit};
    g_opacity = {k->add_int(x, page, "Background Opacity", "0 is clear glass, 100 is solid. Each style has its own.", opacityOf(c), 0, 100, 1, "%d%%", onOpacity, nullptr), opacityOf(c)};
    g_anchor = {k->add_list(x, page, "Position", "Custom keeps it where it is.", anchors, 4, anchor, onAnchor, nullptr), anchor};
    g_x = {k->add_int(x, page, "X Position", "Changing it makes the position Custom.", p.x, 0, 4000, 1, "%d", onX, nullptr), p.x};
    g_y = {k->add_int(x, page, "Y Position", "Changing it makes the position Custom.", p.y, 0, 1080, 1, "%d", onY, nullptr), p.y};
    g_scale = {k->add_int(x, page, "Size", "How big the dial is. Each style has its own size and position.", c.scale, kScaleMin, kScaleMax, 1, "%d%%", onScale, nullptr), c.scale};
    if (colors) k->add_link(x, page, "Colors", "Ten colours, as hex codes.", colors);
    k->add_action(x, page, "Reset to GTA 6 Default", "Colours, opacity, position, size, and every gauge shown again. Units stay, and what it learned about cars.", onReset, nullptr);
    k->add_action(x, page, "Forget Learned Cars", "Rev limits, gear ratios and nitrous times start again, for every car.", onForget, nullptr);
    k->add_header(x, page, "Testing");
    g_diagnostics = {k->add_toggle(x, page, "Diagnostics", "Writes the raw readings to vise.log once a second.", 0, onDiagnostics, nullptr), 0};
    k->add_info(x, page, "Data", "Where the values come from. The gear is estimated only when the game's own can't be read.", dataText, nullptr);
    k->add_info(x, page, "NOS Level", "Where the level comes from. It is estimated only when the game's own can't be read.", nosText, nullptr);

    constexpr const char* names[ColorCount] = {"Housing Background", "Speed Text", "RPM Arc Low", "RPM Arc Mid", "RPM Arc Redline",
                                               "Gear Box Background", "Gear Number", "Fuel Gauge", "NOS Gauge", "Odometer"};
    for (int i = 0; i < ColorCount; i++) {
        const uint32_t rgb = c.colors[static_cast<size_t>(i)];
        g_colors[i].item = colors ? k->add_text_input(x, colors, names[i], "A hex code, such as #35F2FF.", "Colour code (#RRGGBB)", hexText(rgb).c_str(),
                                                      onColor, reinterpret_cast<void*>(static_cast<intptr_t>(i))) : 0;
        g_colors[i].shown = rgb;
    }
    return true;
}

}  // namespace sp::page
