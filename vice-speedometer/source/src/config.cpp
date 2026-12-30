#include "config.h"

#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>
#include <utility>

#include "app.h"

namespace sp {
namespace {

constexpr wchar_t kSettings[] = L"config.ini", kOdometer[] = L"odometer.txt", kCars[] = L"cars.txt", kMileage[] = L"mileage.txt";

std::wstring widen(const std::string& utf8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(std::max(0, n)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// ---------- The writing thread ----------
struct Waiting {
    std::string text;
    bool keepBackup;
    bool forget;      // delete the backup once the new one is there
    unsigned number;  // which request it is: a newer one may come while it's being written
};
struct Disk {
    std::mutex lock;  // held for moments only, never while writing
    std::condition_variable idle;
    std::map<std::wstring, Waiting> waiting;  // the newest text of each file, still here while it's being written
    std::set<std::wstring> damaged;           // files whose replacement couldn't be written: still not worth a backup
    unsigned requests = 0;
    bool running = false, failed = false;
};
Disk& disk() {
    static Disk* d = new Disk;  // never destroyed: the thread may outlive everything else at exit
    return *d;
}

// A temporary file, on the disk before the swap: a crash or a power cut half way leaves the old file. The old one stays
// as .bak, unless it was damaged: then it goes to .bad, so it doesn't take the place of a good backup.
bool writeNow(const std::wstring& path, const std::string& text, bool keepBackup) {
    if (beforeWrite) beforeWrite();
    const std::wstring temp = path + L".tmp", backup = path + (keepBackup ? L".bak" : L".bad");
    const HANDLE f = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &put, nullptr) && put == text.size();
    ok = FlushFileBuffers(f) && ok;
    ok = CloseHandle(f) && ok;
    return ok && ((exists(path) && ReplaceFileW(path.c_str(), temp.c_str(), backup.c_str(), 0, nullptr, nullptr)) ||
                  MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING));
}

void writeAll() {
    Disk& d = disk();
    std::unique_lock<std::mutex> hold(d.lock);
    while (!d.waiting.empty()) {
        const auto [path, job] = *d.waiting.begin();
        hold.unlock();
        const bool ok = writeNow(path, job.text, job.keepBackup);
        if (ok && job.forget) DeleteFileW((path + L".bak").c_str());
        hold.lock();
        d.failed = d.failed || !ok;
        if (ok) d.damaged.erase(path);
        else if (!job.keepBackup) d.damaged.insert(path);
        const auto same = d.waiting.find(path);
        if (same != d.waiting.end() && same->second.number == job.number) d.waiting.erase(same);
    }
    d.running = false;
    d.idle.notify_all();
}

// Returns at once. The thread ends when nothing is waiting; until then std::thread keeps the module loaded, so an unload
// in the middle of a save is safe.
void queueWrite(const std::wstring& path, const std::string& text, bool keepBackup, bool forget) {
    Disk& d = disk();
    const std::lock_guard<std::mutex> hold(d.lock);
    const auto before = d.waiting.find(path);
    if (before != d.waiting.end()) keepBackup = keepBackup && before->second.keepBackup, forget = forget || before->second.forget;
    keepBackup = keepBackup && !d.damaged.count(path);
    d.waiting[path] = {text, keepBackup, forget, ++d.requests};
    if (d.running) return;
    try {
        std::thread(writeAll).detach();
        d.running = true;
    } catch (const std::system_error&) {
        d.failed = true;
    }
}
bool takeFailure() {
    Disk& d = disk();
    const std::lock_guard<std::mutex> hold(d.lock);
    return std::exchange(d.failed, false);
}

// "" when the file isn't there or can't be read. Ours are under 20 KB: more than 64 KB isn't one of them.
std::string readAll(const std::wstring& path) {
    {  // a save still on its way (Kerosene switched the mod off and on) is newer than the file
        Disk& d = disk();
        const std::lock_guard<std::mutex> hold(d.lock);
        const auto w = d.waiting.find(path);
        if (w != d.waiting.end()) return w->second.text;
    }
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    std::string text(65536, '\0');
    DWORD got = 0;
    if (!ReadFile(f, text.data(), static_cast<DWORD>(text.size()), &got, nullptr)) got = 0;
    CloseHandle(f);
    text.resize(got);
    return text;
}

}  // namespace

void (*beforeWrite)() = nullptr;
bool waitForSaves(unsigned ms) {
    Disk& d = disk();
    std::unique_lock<std::mutex> hold(d.lock);
    return d.idle.wait_for(hold, std::chrono::milliseconds(ms), [&d] { return !d.running; });
}

void Store::open(const std::string& folder) {
    const float width = windowWidth_;
    *this = Store();
    windowWidth_ = width;
    folder_ = widen(folder);
    if (folder_.empty()) return;

    const std::wstring settings = folder_ + kSettings, odometer = folder_ + kOdometer;
    std::string text = readAll(settings);
    if (!parseConfig(text, config_) && exists(settings + L".bak")) {
        text = readAll(settings + L".bak");
        const bool restored = parseConfig(text, config_) > 0;
        logText(restored ? "config.ini couldn't be read: using config.ini.bak" : "config.ini couldn't be read: using the defaults");
        goodConfig_ = !exists(settings);
    } else if (exists(settings)) {
        Config unused;
        goodConfig_ = parseConfig(readAll(settings), unused) > 0;
        if (!goodConfig_) logText("config.ini couldn't be read: using the defaults");
    }
    if (!parseOdometer(readAll(odometer), metres_)) {
        parseOdometer(readAll(odometer + L".bak"), metres_);
        goodOdometer_ = !exists(odometer);
        if (!goodOdometer_) logText("odometer.txt couldn't be read: using odometer.txt.bak if there is one");
    }
    savedMetres_ = metres_;
    rides_.parse(text);
    remember();
    saved_ = config_;
}

bool Store::setWindowWidth(float width) {
    if (!inRange(width, 100, 20000)) return false;
    widthKnown_ = true;
    if (placeDue_) placeDue_ = false, dirty_ = true, saveIn_ = 1;
    if (std::fabs(width - windowWidth_) < 0.5f) return false;
    windowWidth_ = width;
    if (cameTo_.set && layoutOf(config_) == cameTo_ && came_.slot() != config_.slot()) startFrom(came_);  // worked out for another width: again
    changes_++;  // the place shown changes, the settings don't: nothing to save
    return true;
}

void Store::changed() {
    changes_++;
    dirty_ = true;
    saveIn_ = 1;
}

void Store::setUnit(Unit unit) { config_.unit = unit == Unit::Kph ? Unit::Kph : Unit::Mph, changed(); }
void Store::setShow(bool show) { config_.show = show, changed(); }
void Store::setOpacity(int percent) { opacityOf(config_) = std::clamp(percent, 0, 100), changed(); }

void Store::setAnchor(Anchor anchor) {
    const Place now = place();
    config_.anchor = static_cast<Anchor>(std::clamp(static_cast<int>(anchor), 0, 3));
    if (config_.anchor == Anchor::Custom) config_.x = now.x, config_.y = now.y;
    else config_.apart = false;
    changed();
}

void Store::setPosition(int x, int y) {
    const Place now = place();
    config_.anchor = Anchor::Custom;
    const bool third = partsOf(config_.look(), config_.in()) == 3;
    if (separate(config_)) {  // as far as all of them can go
        const Place revs = place(Part::Revs), info = place(Part::Info);
        int dx = x - now.x, dy = y - now.y;
        for (const Part part : {Part::Speed, Part::Revs, Part::Info}) {
            if (!hasPart(config_, part)) continue;
            const Place p = place(part);
            dx = std::clamp(dx, -p.x, p.maxX - p.x), dy = std::clamp(dy, -p.y, p.maxY - p.y);
        }
        x = now.x + dx, y = now.y + dy, config_.revsX = revs.x + dx, config_.revsY = revs.y + dy;
        if (third) config_.infoX = info.x + dx, config_.infoY = info.y + dy;
        // One that is off doesn't hold the others back, but stays where it can be seen once it's on again
        config_.revsX = std::clamp(config_.revsX, 0, revs.maxX), config_.revsY = std::clamp(config_.revsY, 0, revs.maxY);
        if (third) config_.infoX = std::clamp(config_.infoX, 0, info.maxX), config_.infoY = std::clamp(config_.infoY, 0, info.maxY);
    }
    config_.x = std::clamp(x, 0, now.maxX);
    config_.y = std::clamp(y, 0, now.maxY);
    changed();
}
void Store::setGauge(Part part, int x, int y) {
    if (part == Part::Both || !hasPart(config_, part) || partsOf(config_) < 2) return setPosition(x, y);
    Place speed = place(Part::Speed), revs = place(Part::Revs), info = place(Part::Info);
    Place& p = part == Part::Revs ? revs : part == Part::Info ? info : speed;
    p.x = std::clamp(x, 0, p.maxX), p.y = std::clamp(y, 0, p.maxY);
    config_.anchor = Anchor::Custom, config_.apart = true;
    config_.x = speed.x, config_.y = speed.y, config_.revsX = revs.x, config_.revsY = revs.y;
    const bool third = partsOf(config_.look(), config_.in()) == 3;
    config_.infoX = third ? info.x : -1, config_.infoY = third ? info.y : -1;
    changed();
}
void Store::setX(int x) { setPosition(x, place().y); }
void Store::setY(int y) { setPosition(place().x, y); }

void Store::setScale(int percent) {
    const Place was = place(), revs = place(Part::Revs), info = place(Part::Info);
    const bool third = separate(config_) && partsOf(config_.look(), config_.in()) == 3;
    config_.scale = std::clamp(percent, kScaleMin, kScaleMax);
    keepMiddle(config_, was, windowWidth_);
    const auto grow = [this](Part part, const Place& old, int& x, int& y) {
        const Place now = place(part);
        x = std::max(0, old.x + static_cast<int>(std::lround((old.w - now.w) / 2))), y = std::max(0, old.y + static_cast<int>(std::lround((old.h - now.h) / 2)));
        const Place in = place(part);
        x = in.x, y = in.y;
    };
    if (separate(config_)) grow(Part::Revs, revs, config_.revsX, config_.revsY);
    if (third) grow(Part::Info, info, config_.infoX, config_.infoY);
    changed();
}
void Store::startFrom(const Config& before) {
    useLayout(config_, layoutOf(before));
    if (partsOf(config_.look(), config_.in()) < 2) config_.apart = false;
    keepMiddle(config_, sp::place(before, windowWidth_), windowWidth_);
    came_ = before, cameTo_ = layoutOf(config_);
}
template <typename Change> void Store::relook(Change change) {
    const Config before = config_;
    change();
    const auto was = before.slot(), now = config_.slot();
    if (was == now) return;
    config_.layouts[was] = layoutOf(before);
    cameTo_ = Layout();
    if (config_.layouts[now].set) useLayout(config_, config_.layouts[now]);
    else if (now >= kStyles && config_.layouts[static_cast<size_t>(Style::Classic)].set) {  // where The Mechanical Vice is on the road
        Config there = config_;
        there.kind = Kind::Car, there.afoot = false, there.ride = static_cast<int>(Style::Classic);
        useLayout(there, config_.layouts[static_cast<size_t>(Style::Classic)]);
        startFrom(there);
    }
    else startFrom(before);
    config_.layouts[now] = Layout();  // the fields of its own have it now
}
Config Store::inCar() const {
    Config c = config_;
    const auto shown = c.slot(), cars = static_cast<size_t>(c.styleOf(Kind::Car));
    c.kind = Kind::Car, c.afoot = false, c.ride = kNoneOwn;
    if (shown == cars) return c;
    c.layouts[shown] = layoutOf(config_);
    if (c.layouts[cars].set) useLayout(c, c.layouts[cars]);
    else keepMiddle(c, place(), windowWidth_);
    c.layouts[cars] = Layout();
    return c;
}
void Store::remember() { styleBefore_ = config_.style, ownBefore_ = config_.own[static_cast<size_t>(config_.kind)]; }
bool Store::setRide(Kind kind, uint64_t model, bool entered) {
    const bool other = kind != config_.kind || model != model_ || config_.afoot;
    if (other) {
        model_ = model;
        relook([&] { config_.kind = kind, config_.afoot = false, config_.ride = rides_.find(model); });
        changes_++;
    }
    if (other || entered) remember();
    return other;
}
bool Store::leave() {
    if (config_.afoot) return false;
    model_ = 0;
    relook([&] { config_.afoot = true, config_.ride = kNoneOwn; });
    remember(), changes_++;
    return true;
}
bool Store::setForRide(bool on) {
    if (!canSetRide() || on == hasRide()) return canSetRide();
    if (!rides_.put(model_, on ? static_cast<int>(config_.look()) : kNoneOwn)) return false;
    relook([&] {
        config_.ride = rides_.find(model_);
        if (!on) return;
        int& own = config_.own[static_cast<size_t>(config_.kind)];  // what the player changed to choose it: the kind's, or the normal one
        if (own < 0) config_.style = styleBefore_;
        else own = ownBefore_;
    });
    remember();
    changed();
    return true;
}
bool Store::setForKind(bool on) {
    if (config_.afoot || on == hasKind()) return !config_.afoot;
    relook([&] {
        config_.own[static_cast<size_t>(config_.kind)] = on ? static_cast<int>(config_.look()) : kNoneOwn;
        if (on && !hasRide()) config_.style = styleBefore_;
    });
    remember();
    changed();
    return true;
}
bool Store::setShown(int style) {
    style = std::clamp(style, 0, kStyles - 1);
    if (!canShow(style)) return false;
    if (hasRide()) {
        rides_.put(model_, style);
        relook([&] { config_.ride = style; });
        changed();
    } else if (hasKind() || !canShow(static_cast<int>(config_.style)) || !everyday(static_cast<Style>(style))) {  // the normal one can't be shown here, or this one can't be the normal one: it's this kind's
        const bool first = !hasKind();
        relook([&] {
            config_.own[static_cast<size_t>(config_.kind)] = style;
            if (first) config_.style = styleBefore_;  // the ones gone through on the way here were only looked at
        });
        changed();
    } else {
        setStyle(static_cast<Style>(style));
    }
    return true;
}
void Store::setStyle(Style style) {
    if (!everyday(style)) return;
    relook([&] { config_.style = static_cast<Style>(std::clamp(static_cast<int>(style), 0, kStyles - 1)); });
    changed();
}
void Store::setStyle(Kind kind, int style) {
    relook([&] { config_.own[static_cast<size_t>(kind)] = style >= 0 && style < kStyles && fits(static_cast<Style>(style), kind) ? style : kNoneOwn; });
    changed();
}
void Store::setGaugeShown(int gauge, bool on) {
    const Place was = place(Part::Speed);
    const bool still = cameTo_.set && layoutOf(config_) == cameTo_;
    int& hidden = config_.hidden[static_cast<size_t>(config_.look())];
    hidden = (on ? hidden & ~gauge : hidden | gauge) & 15;
    if (config_.anchor == Anchor::Custom) {  // the speedometer doesn't move, unless what comes back needs the room
        const Place now = place(Part::Speed);
        config_.x = std::max(0, config_.x + was.x - now.x), config_.y = std::max(0, config_.y + was.y - now.y);
        const Place in = place();
        config_.x = in.x, config_.y = in.y;
    }
    if (still) cameTo_ = layoutOf(config_);  // the box is another, but the player hasn't moved it
    changed();
}

void Store::setColor(int id, uint32_t rgb) {
    if (id < 0 || id >= ColorCount) return;
    config_.colors[static_cast<size_t>(id)] = rgb & 0xFFFFFFu;
    changed();
}
void Store::setOpenKey(uint32_t key, uint32_t mods) { config_.openKey = static_cast<int>(key), config_.openMods = static_cast<int>(mods), changed(); }
void Store::setOpenPad(uint32_t pad) { config_.openPad = static_cast<int>(pad), changed(); }
void Store::setPadShortcut(bool on) { config_.padShortcut = on, changed(); }
void Store::setBound() { config_.bound = true, changed(); }
void Store::setKeyNotice() { config_.keyNotice = true, changed(); }
void Store::reset() { resetLook(config_), cameTo_ = Layout(), changed(); }

void Store::write(const wchar_t* name, const std::string& text, bool& keepBackup, bool forget) {
    if (folder_.empty()) return;
    queueWrite(folder_ + name, text, keepBackup, forget);
    keepBackup = true;
}

void Store::saveSettings() {
    if (!dirty_) return;
    Config out = inCar();
    const Place p = sp::place(out, windowWidth_);
    if (!widthKnown_) {  // the place may come from the guessed width: leave the file's own
        if (out.anchor == Anchor::Custom) out.anchor = saved_.anchor;
        out.x = saved_.x, out.y = saved_.y;
        for (size_t i = 0; i < kSlots; i++) if (i != static_cast<size_t>(out.style)) out.layouts[i] = saved_.layouts[i];
    } else if (out.anchor != Anchor::Custom) {
        out.x = p.x, out.y = p.y;
    }
    write(kSettings, writeConfig(out) + rides_.text(), goodConfig_);
    dirty_ = false, saved_ = out, placeDue_ = !widthKnown_;
}

void Store::saveOdometer() {
    odometerIn_ = 30;
    if (metres_ <= savedMetres_) return;
    write(kOdometer, writeOdometer(metres_), goodOdometer_);
    savedMetres_ = metres_;
}

std::string Store::readCars() const {
    if (folder_.empty()) return {};
    std::string text = readAll(folder_ + kCars);
    return text.empty() ? readAll(folder_ + kCars + L".bak") : text;
}
void Store::writeCars(const std::string& text, bool forget) {
    cars_ = text, forgetCars_ = forget;
    saveCars();
}
void Store::saveCars() {
    bool keep = true;
    carsIn_ = 0;
    write(kCars, cars_, keep, forgetCars_);
}

std::string Store::readMileage(bool backup) {
    if (backup) goodMileage_ = false;  // the main one is no use: it mustn't replace the backup
    return folder_.empty() ? std::string() : readAll(folder_ + kMileage + (backup ? L".bak" : L""));
}
void Store::writeMileage(const std::string& text) {
    mileage_ = text, mileageIn_ = 0;
    write(kMileage, mileage_, goodMileage_);
}

void Store::tick(double dt) {
    if (takeFailure()) {  // which file doesn't matter: save them all again later
        if (!warned_) logText("couldn't save in the mod's data folder; trying again every 30 s");
        warned_ = true;
        dirty_ = true, saveIn_ = 30, savedMetres_ = -1;
        if (!cars_.empty()) carsIn_ = 30;
        if (!mileage_.empty()) mileageIn_ = 30;
    }
    if (carsIn_ > 0 && (carsIn_ -= dt) <= 0) saveCars();
    if (mileageIn_ > 0 && (mileageIn_ -= dt) <= 0) writeMileage(std::string(mileage_));
    if (dirty_ && (saveIn_ -= dt) <= 0) saveSettings();
    if ((odometerIn_ -= dt) <= 0) {
        odometerIn_ = 30;
        if (metres_ - savedMetres_ >= 100 || savedMetres_ < 0) saveOdometer();
    }
}

}  // namespace sp
