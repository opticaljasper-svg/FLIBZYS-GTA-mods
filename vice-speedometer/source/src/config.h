// The one store of settings. The panel and the Kerosene page both change them through these setters.
#pragma once
#include <string>
#include "logic.h"

namespace sp {

class Store {
public:
    // Reads config.ini and odometer.txt from `folder` (UTF-8, closing backslash). "" keeps everything in memory only.
    void open(const std::string& folder);

    const Config& config() const { return config_; }
    Place place() const { return sp::place(config_, windowWidth_); }
    float windowWidth() const { return windowWidth_; }
    float windowPixels() const { return windowPixels_; }  // its height, 0: not known
    void setWindowPixels(float height) { windowPixels_ = height; }
    // The window's width in units, once a draw has told it. TRUE when it changed.
    bool setWindowWidth(float width);
    bool widthKnown() const { return widthKnown_; }  // FALSE: windowWidth is a guess, and no place worked out from it is saved

    void setUnit(Unit unit);
    void setShow(bool show);
    void setStyle(Kind kind, int style);  // of a whole kind; kNoneOwn: the normal one. Each style comes up at its own place
    void setStyle(Style style);  // the normal one
    // What the player is in, and its model (0: not known): its style comes up. entered: just got in. Nothing is saved.
    // TRUE if it's another one than before.
    bool setRide(Kind kind, uint64_t model, bool entered);
    // The style on the screen is this model's own from now on, and the usual one goes back to what it was when the player got
    // in; or none of its own any more. FALSE: the model isn't known, or the list is full.
    bool setForRide(bool on);
    bool canSetRide() const { return model_ != 0 && !config_.afoot; }
    uint64_t rideModel() const { return model_; }
    bool leave();  // the player isn't in anything any more: the normal style. TRUE if they were
    Style usualStyle() const { return config_.afoot ? config_.style : config_.styleOf(config_.kind); }  // what this vehicle has without one of its own
    bool hasRide() const { return config_.ride >= 0; }
    // The same for its whole kind. FALSE: on foot
    bool setForKind(bool on);
    bool hasKind() const { return !config_.afoot && config_.own[static_cast<size_t>(config_.kind)] >= 0; }
    // The style the player sees: this model's own, or its kind's, or the normal one. FALSE: not for this kind of vehicle.
    bool setShown(int style);
    bool canShow(int style) const { return fits(static_cast<Style>(style), config_.afoot ? Kind::Car : config_.kind); }
    void setGaugeShown(int gauge, bool on);  // one of Gauges, on the style on the screen. What is left stays where it is
    void setOpacity(int percent);
    void setAnchor(Anchor anchor);  // Custom keeps the dial where it is
    void setX(int x);
    void setY(int y);
    void setPosition(int x, int y);  // of both gauges, if they are apart: they keep their distance
    void setGauge(Part part, int x, int y);  // one of them: from then on they are apart
    Place place(Part part) const { return gaugePlace(config_, windowWidth_, part); }
    void setScale(int percent);
    void setColor(int id, uint32_t rgb);
    void setOpenKey(uint32_t key, uint32_t mods);
    void setOpenPad(uint32_t pad);
    void setPadShortcut(bool on);
    void setBound();
    void setKeyNotice();
    void reset();

    double metres() const { return metres_; }
    void addMetres(double metres) { metres_ += metres; }

    // Saves the settings 1 s after the last change, and the odometer every 30 s if it grew by 100 m.
    void tick(double dt);
    void saveSettings();  // now, if something changed
    void saveOdometer();  // now, if it grew
    std::string readCars() const;               // cars.txt
    void writeCars(const std::string& text, bool forget = false);  // forget: the backup goes too
    std::string readMileage(bool backup);  // mileage.txt
    void writeMileage(const std::string& text);
    unsigned changes() const { return changes_; }  // goes up with every change

private:
    void changed();
    template <typename Change> void relook(Change change);  // whatever may bring another style up goes through here
    void startFrom(const Config& before);  // a style that has no place yet: where the one before it was
    void remember();  // the styles as they are now, for setForRide and setForKind to go back to
    Config inCar() const;  // the settings as they are with the cars' style on the screen: what the file has
    void write(const wchar_t* name, const std::string& text, bool& keepBackup, bool forget = false);
    void saveCars();

    std::wstring folder_;
    Config config_, saved_;  // saved_: as in the file
    RideStyles rides_;
    uint64_t model_ = 0;
    Style styleBefore_ = Style::Neon;  // the normal style when the player got in
    int ownBefore_ = kNoneOwn;         // and that kind's
    Config came_;            // the settings just before the style on the screen first came up, to work its place out again ...
    Layout cameTo_;          // ... if it's still at this one when the window turns out to be of another width
    float windowWidth_ = 1920, windowPixels_ = 0;
    unsigned changes_ = 1;
    bool widthKnown_ = false, placeDue_ = false;  // placeDue_: a place was left out of the file, waiting for the width
    bool dirty_ = false, goodConfig_ = true, goodOdometer_ = true, warned_ = false;
    std::string cars_;  // the last cars.txt asked for, in case it has to be saved again
    bool forgetCars_ = false;
    double carsIn_ = 0;  // above 0: seconds until that
    std::string mileage_;  // the same for mileage.txt
    double mileageIn_ = 0;
    bool goodMileage_ = true;
    double saveIn_ = 0, odometerIn_ = 30, metres_ = 0, savedMetres_ = 0;
};

// Files are written on a thread of their own: a save takes 7 to 16 ms, too much for the game's.
// Waits until everything is on the disk, at most `ms`. FALSE if it isn't.
bool waitForSaves(unsigned ms);
extern void (*beforeWrite)();  // the tests' way to make the disk slow; null

}  // namespace sp
