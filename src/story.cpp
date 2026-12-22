#include "story.h"

#include "flight.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace {

// Where things are in SHOCK.EXE.
constexpr uint32_t CREDITS = 0x7234c, BRIEFING_1 = 0x728dc, BRIEFING_2 = 0x73458;
constexpr uint32_t BIG_FONT = 0x73b74, SMALL_FONT = 0x73f74;
constexpr int CREDIT_LINES = 89;

constexpr size_t CURSOR = 128;       // in CREDITS.ANL
constexpr uint32_t PATIENCE = 60000;  // a menu goes away after a minute

// Lines of BRIEF/BRIEF.00x.
enum Text : size_t {
    STATISTICS = 149, SHOTS, ON_TARGET, TIME,
    TITLE = 155, PLAY, OPTIONS, QUIT,
    MISSION_TITLE = 159, DIFFICULTY, EASY,
    MISSION = 164, MISSIONS,
    OPTIONS_TITLE = 175, SOUND, MUSIC, OK
};

bool within(int v, int from, int to) { return v >= from && v < to; }

}  // namespace

// ---- settings ----

void Settings::load(const std::string& path) {
    std::ifstream f(path);
    std::string key;
    while (f >> key) {
        if (key == "folder") {
            std::string path;
            std::getline(f >> std::ws, path);
            folders.push_back(path);
            continue;
        }
        if (key == "soundfont") {
            std::getline(f >> std::ws, soundFont);
            continue;
        }
        int v;
        if (!(f >> v)) break;
        if (key == "difficulty") difficulty = std::clamp(v, 0, 2);
        if (key == "checkpoint") checkpoint = std::clamp(v, 0, 4);
        if (key == "sound") sound = std::clamp(v, 0, 15);
        if (key == "music") music = std::clamp(v, 0, 15);
        if (key == "language") language = std::clamp(v, 0, 5);
        if (key == "ultrasound" && v != 0) device = MusicDevice::UltraSound;  // versions 0.1.x
        if (key == "device") device = (MusicDevice)std::clamp(v, 0, 2);
        if (key == "squarepixels") squarePixels = v != 0;
        if (key == "map") map = std::clamp(v, 0, 2);
    }
}

void Settings::save(const std::string& path) const {
    std::ofstream f(path);
    f << "difficulty " << difficulty << "\ncheckpoint " << checkpoint << "\nsound " << sound << "\nmusic " << music
      << "\nlanguage " << language << "\ndevice " << (int)device << "\nsquarepixels " << squarePixels << "\nmap " << map << "\n";
    for (const std::string& folder : folders) f << "folder " << folder << "\n";
    // Last, because versions 0.1.x stop reading here.
    if (!soundFont.empty() && soundFont.find('\n') == std::string::npos) f << "soundfont " << soundFont << "\n";
}

// ---- the story ----

void Story::play() {
    reel(0);
    for (;;) {
        int choice = 0;
        while (choice == 0) {
            host_.audio.stopMusic();
            if (!reel(1)) credits();
            host_.audio.playMusic("OPTIONS");
            do {
                choice = titleMenu();
                if (choice == 2) optionsMenu();
            } while (choice == 2);
            if (choice == 1) choice = missionMenu();
        }
        host_.audio.stopMusic();
        mission(choice);
    }
}

void Story::mission(int now) {
    // Kept before the screens that follow, which the player may leave from.
    auto reached = [&](int done) {
        set_.checkpoint = std::max(set_.checkpoint, done);
        if (save) save();
        now++;
    };
    auto fly = [&](int stage) {
        if (flightAvailable(program_, host_.data)) return runFlight(host_, program_, stage, set_.difficulty);
        SDL_Log("flying mission %d: files missing", stage + 1);
        return true;
    };
    if (now == 1) {
        reel(2);
        if (!fly(0)) return ending(1);
        reached(1);
    }
    LevelStats stats;
    auto walk = [&](int n) {
        LevelRun run(host_, program_, set_.difficulty, n);
        if (!run.load()) {
            SDL_Log("level %d: files missing", n);
            throw Leave{};
        }
        if (onLevel) onLevel(&run);
        try {
            run.run();
        } catch (...) {
            if (onLevel) onLevel(nullptr);
            throw;
        }
        if (onLevel) onLevel(nullptr);
        stats = run.stats();
        return run.outcome;
    };
    if (now == 2) {
        reel(3);
        if (walk(1) != Outcome::Complete) return ending(2);
        reached(2);
        reel(4);
        statistics(1, stats);
    }
    if (now == 3) {
        reel(5);
        if (!fly(1)) return ending(3);
        reached(3);
    }
    if (now == 4) {
        reel(6);
        Outcome o = walk(2);
        if (o == Outcome::OutOfTime) return ending(-4);
        if (o != Outcome::Complete) return ending(4);
        reached(4);
        reel(7);
        statistics(2, stats);
    }
    if (now == 5) {
        reel(8);
        reel(9);
        if (walk(3) != Outcome::Complete) return ending(5);
        reel(10);
        statistics(3, stats);
        credits();
    }
}

bool Story::video(const std::string& name, bool silent) {
    std::shared_ptr<DataFile> f = host_.data.open(name);
    Fmv v;
    static uint8_t half = 0;
    half ^= 0x80;
    if (!f || !v.open(f, 0, half)) return false;
    host_.setRate(15);
    host_.audio.beginVideo();
    bool end = false, next = false;
    while (!end && !next && v.step(host_.scr)) {
        if (!silent) host_.audio.queueVideo(v.sound());
        host_.show();
        Mouse m = host_.clicked();
        end = host_.takeKey() || m.left;
        next = m.right;
    }
    return end;
}

bool Story::reel(int n) {
    const char* background = n == 6 ? "VOC/WIND.VOC" : n == 8 || n == 9 ? "VOC/ATMOS2.VOC" : nullptr;
    const char* voices = set_.language == 1 ? "FRENCH/" : set_.language == 2 ? "GERMAN/" : nullptr;
    if (background && !voices) host_.audio.play(host_.audio.loadVoc(background), 1, true);
    host_.flushInput();
    bool ended = false, translated = false;
    for (int i = 0; !ended; i++) {
        std::string name = "INT" + std::to_string(n) + "_" + std::to_string(i);
        if (!host_.data.exists("INTRO/" + name + ".AVS")) break;
        if (translated) host_.audio.stopSounds();
        translated = false;
        if (voices)
            if (Sound voice = host_.audio.loadVoc(voices + name + ".VOC")) {
                host_.audio.play(voice, 0);
                translated = true;
            }
        ended = video("INTRO/" + name + ".AVS", translated);
        if (ended) break;
        if (n == 2 && i == 9) briefing(1);
        if (n == 5 && i == 5) briefing(2);
        if (n == 9 && i == 11) host_.audio.stopSounds();
    }
    host_.flushInput();
    host_.audio.stopSounds();
    return ended;
}

void Story::ending(int n) {
    host_.flushInput();
    std::string pick = std::to_string(1 + host_.random() % 3);
    if (n == 1) video("INTRO/SPACE" + pick + ".AVS");
    if (n == 3) video("INTRO/VALLEY" + pick + ".AVS");
    if (n == -4) video("INTRO/OUTATIME.AVS");
    if (n == 2 || n == 4 || n == 5 || n == -4) video("INTRO/LASTSHOT.AVS");
    if (n == 5 || n == -4) video("INTRO/3GL.AVS");
    video("INTRO/THEEND.AVS");
}

// ---- screens ----

void Story::loadText() {
    lines_.clear();
    Bytes b;
    host_.data.load("BRIEF/BRIEF.00" + std::to_string(set_.language), b);
    std::string s;
    for (uint8_t c : b) {
        s += (char)c;
        if (c == '\n') {
            lines_.push_back(s);
            s.clear();
        }
    }
    if (!s.empty()) lines_.push_back(s);
}

const std::string& Story::line(size_t i) const {
    static const std::string none;
    return i < lines_.size() ? lines_[i] : none;
}

// The line ends are part of the texts, and count as a space each when centring.
void Story::write(bool big, int x, int y, const std::string& s) {
    auto glyph = [&](char c) { return (size_t)program_.at(big ? BIG_FONT : SMALL_FONT, (uint8_t)c); };
    auto width = [&](size_t g) { return g == 0 || g >= font_.size() ? (big ? 8 : 6) : font_[g].w + 2; };
    if (x < 0) {
        int w = 0;
        for (char c : s) w += width(glyph(c));
        x = 160 - w / 2;
    }
    for (char c : s) {
        size_t g = glyph(c);
        if (g != 0 && g < font_.size()) host_.scr.draw(font_[g], x, y);
        x += width(g);
    }
}

bool Story::openScreen(const std::string& picture, Image& back, Palette& pal) {
    before_ = host_.scr.dac;
    host_.fadeOut(before_);
    pal = {};
    if (!loadLbm(host_.data, picture, back, pal)) return false;
    // The first eight colours are the letters'.
    for (int i = 0; i < 8; i++)
        for (int c = 0; c < 3; c++) pal[(size_t)(i * 3 + c)] = (uint8_t)(i << 3);
    host_.scr.drawBackdrop(back, 0, 0);
    host_.fadeIn(pal);
    loadText();
    AnlReader r;
    if (!r.load(host_.data, "BRIEF/CREDITS.ANL")) return false;
    font_.assign(1, Image());
    for (int i = 0; i < r.count(); i++) {
        font_.emplace_back();
        if (!r.next(font_.back())) return false;
        font_.back().ax = 0;
    }
    if (font_.size() <= CURSOR) return false;
    host_.flushInput();
    return true;
}

void Story::closeScreen(const Palette& pal) {
    host_.fadeOut(pal);
    host_.scr.clear();
    host_.scr.dac = before_;
    host_.flushInput();
}

// Runs a menu until it is done or its minute is over, touched or not, as in the original: `click` answers a press of a button
// and returns true to finish, `text` writes what is on the screen.
void Story::menu(const std::string& picture, const std::function<bool(const Mouse&)>& click,
                 const std::function<void()>& text) {
    Image back;
    Palette pal;
    if (!openScreen(picture, back, pal)) throw Leave{};
    host_.setRate(30);
    bool done = false;
    for (uint32_t start = host_.millis(); !done && host_.millis() - start <= PATIENCE;) {
        Mouse m = host_.clicked();
        if (m.any()) done = click(m);
        host_.scr.drawBackdrop(back, 0, 0);
        text();
        host_.scr.draw(font_[CURSOR], m.x, m.y);
        host_.show();
    }
    closeScreen(pal);
}

int Story::titleMenu() {
    int choice = 0;
    auto click = [&](const Mouse& m) {
        if (within(m.y, 80, 101)) choice = 1;
        if (within(m.y, 110, 131)) choice = 2;
        if (within(m.y, 140, 161)) throw Leave{};
        return choice != 0;
    };
    menu("STILLS/LVL0_000.LBM", click, [&] {
        write(true, -1, 15, line(TITLE));
        write(false, -1, 80, line(PLAY));
        write(false, -1, 110, line(OPTIONS));
        write(false, -1, 140, line(QUIT));
    });
    return choice;
}

int Story::missionMenu() {
    int choice = 0;
    auto click = [&](const Mouse& m) {
        if (within(m.y, 70, 91)) set_.difficulty = (set_.difficulty + 1) % 3;
        if (within(m.y, 100, 125) && (++mission_ == 6 || mission_ > set_.checkpoint + 1)) mission_ = 1;
        if (within(m.y, 140, 161)) choice = mission_;
        if (mission_ > 3 && set_.difficulty == 0) set_.difficulty = 1;
        return choice != 0;
    };
    inMissionMenu = true;
    menu("STILLS/LVL0_001.LBM", click, [&] {
        write(true, -1, 15, line(MISSION_TITLE));
        write(false, 20, 70, line(DIFFICULTY));
        write(false, 170, 70, line(EASY + (size_t)set_.difficulty));
        write(false, 20, 100, line(MISSION));
        write(false, 120, 100, line(MISSIONS + (size_t)(mission_ - 1) * 2));
        write(false, 120, 112, line(MISSIONS + (size_t)(mission_ - 1) * 2 + 1));
        write(false, -1, 140, line(PLAY));
    });
    inMissionMenu = false;
    return choice;
}

void Story::optionsMenu() {
    auto slider = [&](int y, int v) {
        auto put = [&](char c, int x) {
            size_t g = (size_t)program_.at(SMALL_FONT, c);
            if (g < font_.size()) host_.scr.draw(font_[g], x, y);
        };
        put('<', 60);
        put('[', 78);
        put('(', 90);
        for (int i = 0; i < v; i++) put('*', 98 + i * 8);
        put(')', 98 + v * 8);
        put(']', 107 + v * 8);
        put('>', 241);
    };
    auto click = [&](const Mouse& m) {
        int step = within(m.x, 60, 76) ? -1 : within(m.x, 240, 256) ? 1 : 0;
        if (within(m.y, 80, 101)) set_.sound = std::clamp(set_.sound + step, 0, 15);
        if (within(m.y, 140, 161)) set_.music = std::clamp(set_.music + step, 0, 15);
        host_.setVolumes(set_.sound, set_.music);
        return within(m.y, 170, 191);
    };
    menu("STILLS/LVL0_002.LBM", click, [&] {
        write(true, -1, 15, line(OPTIONS_TITLE));
        write(false, -1, 50, line(SOUND));
        write(false, -1, 110, line(MUSIC));
        write(false, -1, 170, line(OK));
        slider(80, set_.sound);
        slider(140, set_.music);
    });
    if (save) save();
}

void Story::statistics(int level, const LevelStats& s) {
    Image back;
    Palette pal;
    if (!openScreen("STILLS/LVL" + std::to_string(level) + "_MAN.LBM", back, pal)) return;
    host_.setRate(30);
    char time[32];
    uint32_t seconds = s.millis / 1000;
    std::snprintf(time, sizeof time, "%u:%02u", seconds / 60, seconds % 60);
    write(true, -1, 15, line(STATISTICS));
    write(false, 50, 80, line(SHOTS));
    write(false, 210, 80, std::to_string(s.shots));
    write(false, 50, 110, line(ON_TARGET));
    write(false, 210, 110, std::to_string(s.shots ? s.hits * 100 / s.shots : 0) + "%");
    write(false, 50, 140, line(TIME));
    write(false, 210, 140, time);
    while (!host_.clicked().any() && !host_.takeBomb()) host_.show();
    closeScreen(pal);
}

void Story::credits() {
    if (!program_.ok()) return;
    Image back;
    Palette pal;
    if (!openScreen("STILLS/LVL0_003.LBM", back, pal)) return;
    host_.setRate(22);
    host_.audio.playCd(1, 3);
    for (int y = 199; y > -1321 && !host_.clicked().any(); y--) {
        host_.scr.drawBackdrop(back, 0, 0);
        for (int i = 0; i < CREDIT_LINES; i++) {
            uint32_t row = CREDITS + (uint32_t)i * 16;
            int at = y + program_.at(row, 2);
            if (at > -20 && at < Screen::H)
                write(program_.at(row) != 0, program_.at(row, 1), at, program_.text((uint32_t)program_.at(row, 3)));
        }
        host_.show();
    }
    host_.audio.stopCd();
    closeScreen(pal);
}

// A briefing is a script of {frame, command, a, b, c}.
void Story::briefing(int n) {
    if (!program_.ok()) return;
    enum { SetLine = 1, Animation, AnimationAndColours, Keep, Advance, Remove, Restart, ClearLines, End, Voice };
    uint32_t script = n == 1 ? BRIEFING_1 : BRIEFING_2;

    Palette outside = host_.scr.dac, pal = outside;
    host_.fadeOut(outside);
    Image back;
    if (!loadLbm(host_.data, "BRIEF/SCREEN.LBM", back, pal)) return;
    pal[0] = pal[1] = pal[2] = 0;
    host_.scr.drawBackdrop(back, 0, 0);
    host_.fadeIn(pal);
    loadText();
    std::vector<Image> letters;
    if (!loadAnl(host_.data, "BRIEF/SM_FONT.ANL", letters, 0xc2)) return;
    for (Image& i : letters) i.ax = 0;

    std::string left[5], right[11];
    AnlReader anim;
    Image picture;
    bool shown = false;
    int px = 0, py = 0, advance = 0;
    const char* voices = set_.language == 1 ? ".001" : set_.language == 2 ? ".002" : ".000";
    auto text = [&](int x, int y, const std::string& s) {
        for (uint8_t c : s) {
            if (c <= 0x20 || c - 0x20u >= letters.size()) {
                x += 4;
                continue;
            }
            host_.scr.draw(letters[c - 0x20u], x, y);
            x += letters[c - 0x20u].w + 2;
        }
    };

    host_.setRate(10);
    host_.flushInput();
    bool end = false;
    for (int frame = 0, i = 0; !end && !host_.clicked().any(); frame++) {
        for (; !end && program_.at(script + (uint32_t)i * 20) <= frame; i++) {
            uint32_t row = script + (uint32_t)i * 20;
            int a = program_.at(row, 2), b = program_.at(row, 3), c = program_.at(row, 4);
            std::string name = "BRIEF/";
            switch (program_.at(row, 1)) {
                case SetLine:
                    if (a == 0 && b >= 0 && b < 5) left[b] = line((size_t)c);
                    if (a == 1 && b >= 0 && b < 11) right[b] = line((size_t)c);
                    break;
                case AnimationAndColours:
                    loadPaletteTail(host_.data, name + program_.text((uint32_t)c) + ".PAL", pal, 144);
                    host_.scr.dac = pal;
                    [[fallthrough]];
                case Animation:
                    anim.load(host_.data, name + program_.text((uint32_t)c) + ".ANL");
                    px = a;
                    py = b;
                    break;
                case Keep: {
                    host_.scr.drawBackdrop(back, 0, 0);
                    if (shown) host_.scr.draw(picture, px, py);
                    back.w = Screen::W;
                    back.h = Screen::H;
                    back.px.assign(host_.scr.px.begin(), host_.scr.px.end());
                    break;
                }
                case Advance:
                    advance += a;
                    break;
                case Remove:
                    shown = false;
                    break;
                case Restart:
                    anim.rewind();
                    break;
                case ClearLines:
                    if (a == 0) std::fill(std::begin(left), std::end(left), "");
                    if (a == 1) std::fill(std::begin(right), std::end(right), "");
                    break;
                case Voice:
                    host_.audio.stopSounds();
                    host_.audio.play(host_.audio.loadVoc(name + program_.text((uint32_t)c) + voices), 0);
                    break;
                default:
                    end = true;
            }
        }
        host_.scr.drawBackdrop(back, 0, 0);
        if (advance > 0) {
            shown = anim.next(picture);
            advance--;
        }
        if (shown) host_.scr.draw(picture, px, py);
        for (int k = 0; k < 5; k++) text(15, 133 + k * 9, left[k]);
        for (int k = 0; k < 11; k++) text(217, 12 + k * 9, right[k]);
        host_.show();
    }
    host_.audio.stopSounds();
    host_.fadeOut(pal);
    host_.scr.clear();
    host_.scr.dac = outside;
    host_.flushInput();
}
