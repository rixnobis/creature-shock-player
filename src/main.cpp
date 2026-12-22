// Creature Shock player. Without an action it opens a window with a launcher; see usage() for the rest.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

#include "flight.h"
#include "imgui.h"
#include "map.h"
#include "robot.h"
#include "shoot.h"
#include "story.h"

#ifdef _WIN32
#include <io.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

void usage(const char* self) {
    std::fprintf(stderr,
                 "usage: %s [--gamedata <folder or disc image>]... [action] [options]\n"
                 "actions\n"
                 "  (none)                 open the launcher\n"
                 "  --playthrough          the whole game from its first video\n"
                 "  --mission <1-5>        the story from there on\n"
                 "  --play <1-3> [node]    walk a level, from a place given in hex\n"
                 "  --shoot <500-508>      one light-gun scene\n"
                 "  --fly <1-2>            a flying mission: space, canyon\n"
                 "  --seg <1-3> <number>   one video of a level\n"
                 "  --standalone <file>    one video file, such as INTRO/INT0_0.AVS\n"
                 "  --screen <name>        title, missions, options, credits, stats1-3, briefing1, briefing2\n"
                 "  --dump <1-3>           print the map of a level\n"
                 "  --wav <tune> <file>    write a minute of a tune, such as B1G, as a .wav file\n"
                 "  --selftest             check what can be checked without the game\n"
                 "  --files                print what was found\n"
                 "options\n"
                 "  --difficulty <0-2>     easy, medium, hard\n"
                 "  --ultrasound           music on the Gravis UltraSound's instruments\n"
                 "  --soundfont <file>     music on a SoundFont (.sf2)\n"
                 "  --robot <file>         no window: play from a list of actions (see src/robot.h)\n"
                 "  --auto <frames>        no window: the player plays by itself for so long\n"
                 "  --lose                 with --auto, never fight back\n"
                 "  --unhurt               with --auto, the flying missions cannot be lost by damage\n"
                 "  --record <folder>      with --auto, save every picture and the sound\n",
                 self);
}

bool writeWav(Audio& audio, const std::string& tune, const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    constexpr uint32_t frames = MIX_RATE * 60;
    bool ok = writeWavHeader(f, frames);
    audio.playMusic(tune);
    std::vector<int16_t> buf(MIX_RATE / 10 * 2);
    for (uint32_t i = 0; i < frames; i += MIX_RATE / 10) {
        std::fill(buf.begin(), buf.end(), (int16_t)0);
        audio.render(buf.data(), MIX_RATE / 10);
        ok &= std::fwrite(buf.data(), 2, buf.size(), f) == buf.size();
    }
    return std::fclose(f) == 0 && ok;
}

// Runs on the build machines, which have no game files.
bool selfTest() {
    int bad = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("%-40s %s\n", what, ok ? "ok" : "FAILED");
        bad += !ok;
    };
    check("left edge", Graph::zoneAt(10, 100, 0x02) == 0x102);
    check("left of the middle", Graph::zoneAt(100, 100, 0x08) == 0x108);
    check("middle goes before right of it", Graph::zoneAt(200, 100, 0x11) == 0x101);
    check("right of the middle", Graph::zoneAt(200, 100, 0x10) == 0x110);
    check("right edge", Graph::zoneAt(310, 100, 0x04) == 0x104);
    check("nothing between edge and middle", Graph::zoneAt(30, 100, 0x7f) == 0 && Graph::zoneAt(250, 100, 0x7f) == 0);
    check("top and bottom", Graph::zoneAt(100, 5, 0x20) == 0x120 && Graph::zoneAt(100, 195, 0x40) == 0x140);

    check("map", LevelMap::placeOf(1, 0) >= 0 && LevelMap::placeOf(2, 0x5608) >= 0 && LevelMap::placeOf(3, 4) == -1);

    Screen s;
    Image i;
    i.w = i.h = 2;
    i.px = {1, 0, 2, 3};
    s.draw(i, 0, 0);
    s.draw(i, 319, 199);
    s.drawScaled(i, 100, 100, 2.0f);
    check("sprites", s.px[0] == 1 && s.px[1] == 0 && s.px[320] == 2 && s.px[63999] == 1);
    check("sprites, scaled", s.px[100 * 320 + 101] == 1 && s.px[103 * 320 + 103] == 3 && s.px[101 * 320 + 102] == 0);

    std::unique_ptr<MusicSynth> fm = makeFmSynth();
    Bytes song(56, 0);
    song[6] = 40;
    song[36] = 1;
    const uint8_t organ[16] = {0x21, 0x21, 0x3e, 0x00, 0xf0, 0xf0, 0x0f, 0x0f, 0, 0, 0};
    std::copy(std::begin(organ), std::end(organ), song.begin() + 40);
    fm->setBank(song);
    fm->event(0xc0, 0, 0);
    fm->event(0x90, 69, 127);
    std::vector<int16_t> out(MIX_RATE * 2, 0);
    fm->render(out.data(), MIX_RATE);
    int crossings = 0;
    for (size_t k = 2; k < out.size(); k += 2) crossings += out[k - 2] < 0 && out[k] >= 0;
    std::printf("the A above middle C: %d Hz\n", crossings);
    check("music", crossings > 425 && crossings < 455);
    return bad == 0;
}

class Player {
  public:
    Player() : audio(data), host(data, audio), story(host, program, settings) {
        story.save = [this] { save(); };
        story.onLevel = [this](LevelRun* l) { setLevel(l); };
    }

    GameData data;
    Audio audio;
    Host host;
    Program program;
    Settings settings;
    Story story;
    LevelRun* level = nullptr;
    LevelMap map;

    void setLevel(LevelRun* l) {
        level = l;
        if (!l) return;
        map.enter(l->level);
        l->onNode = [this](uint32_t node) { map.visit(node); };
    }

    void showMap(int mode) {
        if (mode != LevelMap::Off) lastMap_ = mode;
        settings.map = mode;
        host.setSide(mode != LevelMap::Off ? 0.4f : 0.0f);
    }

    void save() {
        settings.sound = host.soundVolume;
        settings.music = host.musicVolume;
        settings.squarePixels = host.squarePixels;
        if (!settingsPath_.empty()) settings.save(settingsPath_);
    }

    bool window() {
        if (!host.openWindow()) return false;
        if (!audio.openDevice()) SDL_Log("no sound: %s", SDL_GetError());
        if (char* dir = SDL_GetPrefPath("rixnobis", "creature-shock-player")) {
            settingsPath_ = std::string(dir) + "settings.txt";
            map.setFolder(dir);
            SDL_free(dir);
            settings.load(settingsPath_);
            if (!data.any())
                for (const std::string& f : settings.folders) addFolder(f);
        }
        host.menus = [this] { menus(); };
        host.panels = [this] { panels(); };
        host.onTab = [this] { showMap(settings.map != LevelMap::Off ? LevelMap::Off : lastMap_); };
        showMap(settings.map);
        return true;
    }

    // Folders given in the launcher are remembered, those on the command line are not.
    void addFolder(const std::string& path, bool window = false) {
        if (data.addRoot(path)) {
            if (!program.ok()) program.load(data);
            message_.clear();
            if (window && std::ranges::find(settings.folders, path) == settings.folders.end()) {
                settings.folders.push_back(path);
                save();
            }
        } else {
            message_ = "No Creature Shock files in " + path;
        }
    }

    void apply() {
        host.setVolumes(settings.sound, settings.music);
        host.squarePixels = settings.squarePixels;
        audio.setMusicDevice(settings.device, settings.soundFont);
    }

    bool ready() const { return data.exists("PAL/DEFAULT.PAL"); }

    void playLevel(int n, uint32_t node) {
        LevelRun run(host, program, settings.difficulty, n);
        if (!run.load()) {
            message_ = "The files of level " + std::to_string(n) + " are missing.";
            std::fprintf(stderr, "%s\n", message_.c_str());
            return;
        }
        setLevel(&run);
        try {
            Outcome o = run.run(node);
            LevelStats s = run.stats();
            std::printf("level %d: outcome %d, %d shots, %d hits, %u ms\n", n, (int)o, s.shots, s.hits, s.millis);
        } catch (...) {
            level = nullptr;
            throw;
        }
        level = nullptr;
    }

    void playFlight(int stage) {
        if (!flightAvailable(program, data)) throw std::runtime_error("The files of the flying missions are missing.");
        const uint32_t start = host.millis();
        bool won = runFlight(host, program, stage, settings.difficulty);
        std::printf("flying mission %d: %s after %u s\n", stage + 1, won ? "won" : "lost",
                    unsigned(host.millis() - start) / 1000);
    }

    void playGallery(int stage) {
        LevelRun run(host, program, settings.difficulty, stage < 4 ? 1 : 2);
        if (!run.load()) return;
        setLevel(&run);
        audio.playMusic("B1G");
        try {
            runShootStage(run, program, stage);
            std::printf("health %d, %d shots\n", run.player.health, run.player.shots);
        } catch (...) {
            level = nullptr;
            throw;
        }
        level = nullptr;
    }

    void playSegment(int n, int index) {
        Graph g;
        std::shared_ptr<DataFile> f = data.open("LEVEL" + std::to_string(n) + ".DAT");
        Fmv v;
        if (!f || !g.load(data, n) || !v.open(f, g.video(index), 0)) {
            message_ = "No such video.";
            return;
        }
        host.setRate(15);
        audio.beginVideo();
        while (v.step(host.scr)) {
            audio.queueVideo(v.sound());
            host.show();
            if (host.takeKey()) break;
        }
    }

    bool playScreen(const std::string& name) {
        if (name == "title") std::printf("%d\n", story.titleMenu());
        else if (name == "missions") std::printf("%d\n", story.missionMenu());
        else if (name == "options") story.optionsMenu();
        else if (name == "credits") story.credits();
        else if (name == "briefing1") story.briefing(1);
        else if (name == "briefing2") story.briefing(2);
        else if (name.size() == 6 && name.starts_with("stats")) story.statistics(name[5] - '0', {120, 87, 754000});
        else return false;
        return true;
    }

    // The launcher: draws until something is picked, runs it, and comes back.
    void shell() {
        for (;;) {
            try {
                host.drawIdle();
                if (std::function<void()> job = std::move(job_)) {
                    job_ = nullptr;
                    message_.clear();
                    host.reset();
                    host.scr.clear();
                    apply();
                    job();
                    host.reset();
                }
            } catch (Leave) {
                host.reset();
                save();
            } catch (const std::runtime_error& e) {
                host.reset();
                message_ = e.what();
                std::fprintf(stderr, "%s\n", e.what());
            }
        }
    }

  private:
    std::string settingsPath_, message_;
    int lastMap_ = LevelMap::Paper;
    std::function<void()> job_;
    char folder_[1024] = "", file_[64] = "INTRO/INT0_0.AVS", node_[16] = "0";
    int level_ = 1, segment_ = 0, gallery_ = 0;
    std::mutex pickedLock_;
    std::string picked_, pickedFont_;

    static void SDLCALL onPicked(void* self, const char* const* files, int) {
        auto* p = (Player*)self;
        std::lock_guard g(p->pickedLock_);
        if (files && files[0]) p->picked_ = files[0];
    }

    static void SDLCALL onFont(void* self, const char* const* files, int) {
        auto* p = (Player*)self;
        std::lock_guard g(p->pickedLock_);
        if (files && files[0]) p->pickedFont_ = files[0];
    }

    void useDevice(MusicDevice d, const std::string& font) {
        if (audio.setMusicDevice(d, font)) {
            settings.device = d;
            settings.soundFont = font;
            save();
            return;
        }
        std::string text = d == MusicDevice::SoundFont ? "This is not a SoundFont the player can use:\n" + font
                                                       : "The UltraSound's instruments are not in your copy of the game.";
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Creature Shock", text.c_str(), nullptr);
        audio.setMusicDevice(settings.device, settings.soundFont);
    }
    void useDevice(MusicDevice d) { useDevice(d, settings.soundFont); }

    void menus() {
        if (ImGui::BeginMenu("Sound")) {
            bool changed = ImGui::SliderInt("Sound", &host.soundVolume, 0, 15);
            changed |= ImGui::SliderInt("Music", &host.musicVolume, 0, 15);
            if (changed) {
                host.applyVolumes();
                save();
            }
            ImGui::SeparatorText("Music plays on");
            MusicDevice now = audio.musicDevice();
            if (ImGui::MenuItem("Sound Blaster", nullptr, now == MusicDevice::SoundBlaster))
                useDevice(MusicDevice::SoundBlaster);
            if (ImGui::MenuItem("Gravis UltraSound", nullptr, now == MusicDevice::UltraSound))
                useDevice(MusicDevice::UltraSound);
            if (!settings.soundFont.empty()) {
                std::string file = settings.soundFont.substr(settings.soundFont.find_last_of("/\\") + 1);
                if (ImGui::MenuItem(file.c_str(), nullptr, now == MusicDevice::SoundFont))
                    useDevice(MusicDevice::SoundFont);
            }
            if (ImGui::MenuItem("A SoundFont...")) {
                static constexpr SDL_DialogFileFilter kinds[] = {{"SoundFont", "sf2"}};
                SDL_ShowOpenFileDialog(onFont, this, nullptr, kinds, 1, nullptr, false);
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Map")) {
            constexpr const char* names[] = {"None, as in the original", "A sheet of paper to draw on",
                                             "The answers"};
            for (int i = 0; i < 3; i++)
                if (ImGui::MenuItem(names[i], i != 0 && i == lastMap_ ? "Tab" : nullptr, settings.map == i)) {
                    showMap(i);
                    save();
                }
            ImGui::EndMenu();
        }
    }

    void panels() {
        std::string font;
        {
            std::lock_guard g(pickedLock_);
            if (!picked_.empty()) addFolder(picked_, true);
            picked_.clear();
            std::swap(font, pickedFont_);
        }
        if (!font.empty()) useDevice(MusicDevice::SoundFont, font);
        if (!host.running()) launcher();
        if (host.showDebug) debug();
        if (settings.map != LevelMap::Off) {
            ImGuiViewport* v = ImGui::GetMainViewport();
            float w = v->WorkSize.x * host.side();
            ImGui::SetNextWindowPos({v->WorkPos.x + v->WorkSize.x - w, v->WorkPos.y});
            ImGui::SetNextWindowSize({w, v->WorkSize.y});
            ImGui::Begin("Map", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
            map.draw((LevelMap::Mode)settings.map, level ? level->facing : 0);
            ImGui::End();
        }
    }

    void launcher() {
        ImGuiViewport* v = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(v->GetWorkCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
        ImGui::Begin("Creature Shock", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        if (!ready()) {
            ImGui::TextUnformatted("This player needs the files of the game: its two discs, as images or as\n"
                                   "folders, or the folder it was installed in.");
        }
        ImGui::InputTextWithHint("##folder", "folder or disc image", folder_, sizeof folder_);
        ImGui::SameLine();
        if (ImGui::Button("Add") && folder_[0]) addFolder(folder_, true);
        ImGui::SameLine();
        if (ImGui::Button("Browse...")) SDL_ShowOpenFolderDialog(onPicked, this, nullptr, nullptr, false);
        if (!message_.empty()) ImGui::TextUnformatted(message_.c_str());
        if (ready()) {
            if (!program.ok())
                ImGui::TextUnformatted("SHOCK.EXE is missing: no menus, credits, briefings or light-gun scenes.");
            ImGui::SeparatorText("Play");
            if (ImGui::Button("Play the game")) job_ = [this] { story.play(); };
            for (int m = 1; m <= 5; m++) {
                ImGui::SameLine();
                if (ImGui::Button(("Mission " + std::to_string(m)).c_str())) job_ = [this, m] { story.mission(m); };
            }
            bool changed = ImGui::Combo("Difficulty", &settings.difficulty, "Easy\0Medium\0Hard\0");
            changed |= ImGui::Combo("Language", &settings.language,
                                    "English\0French\0German\0Italian\0Spanish\0Portuguese\0");
            if (changed) save();
            ImGui::SeparatorText("Look around");
            const char* levels[] = {"1", "2", "3"};
            int l = level_ - 1;
            if (ImGui::Combo("Level", &l, levels, 3)) level_ = l + 1;
            ImGui::InputText("Place", node_, sizeof node_, ImGuiInputTextFlags_CharsHexadecimal);
            ImGui::SameLine();
            if (ImGui::Button("Walk"))
                job_ = [this] { playLevel(level_, (uint32_t)std::strtoul(node_, nullptr, 16)); };
            ImGui::Combo("Light-gun scene", &gallery_, "500\000501\000502\000503\000504 (never used)\000505\000506\000507\000508\0");
            ImGui::SameLine();
            if (ImGui::Button("Shoot")) job_ = [this] { playGallery(gallery_); };
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Flying missions");
            ImGui::SameLine();
            if (ImGui::Button("Space")) job_ = [this] { playFlight(0); };
            ImGui::SameLine();
            if (ImGui::Button("Canyon")) job_ = [this] { playFlight(1); };
            ImGui::InputInt("Video", &segment_);
            ImGui::SameLine();
            if (ImGui::Button("Show")) job_ = [this] { playSegment(level_, segment_); };
            ImGui::InputText("File", file_, sizeof file_);
            ImGui::SameLine();
            if (ImGui::Button("Show##file")) job_ = [this] { story.video(file_); };
        }
        ImGui::End();
    }

    void debug() {
        if (ImGui::Begin("Debug", &host.showDebug, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("music: %s", audio.musicName().c_str());
            if (!level) {
                ImGui::TextUnformatted("no level running");
                ImGui::End();
                return;
            }
            LevelRun& l = *level;
            ImGui::Text("level %d, node %04x, back to %04x", l.level, l.node, l.returnNode);
            ImGui::Text("video %d, frame %d of %d, %s", l.video, l.frame, l.videoFrames,
                        l.interactive ? "interactive" : "scene");
            ImGui::Text("health %d of %d, ammunition %d (up to %d), bombs %d", l.player.health, l.player.maxHealth,
                        l.player.ammo, l.player.ammoLimit, l.player.bombs);
            ImGui::Text("shots %d, hits %d", l.player.shots, l.player.hits);
            ImGui::Text("ways out %02x, clicked %03x, facing %d, threat %02x", l.zones, l.click, l.facing, l.threat);
            ImGui::Text("timer %d, countdown %d, chance of an ambush %d of 256", l.timer, l.countdown,
                        l.ambushChance);
            if (ImGui::BeginTable("monsters", 5, ImGuiTableFlags_Borders)) {
                for (const char* c : {"target", "health", "damage", "beaten at", "in the picture"})
                    ImGui::TableSetupColumn(c);
                ImGui::TableHeadersRow();
                for (int i = 0; i < 4; i++) {
                    ImGui::TableNextRow();
                    int cells[5] = {i, l.monsterHealth[i], l.monsterDamage[i], l.monsterLimit[i],
                                    l.fmv.targets()[i].bits != nullptr};
                    for (int c : cells) {
                        ImGui::TableNextColumn();
                        ImGui::Text("%d", c);
                    }
                }
                ImGui::EndTable();
            }
            if (ImGui::Button("Full health")) l.player.health = l.player.maxHealth;
            ImGui::SameLine();
            if (ImGui::Button("Full ammunition")) l.player.ammo = l.player.ammoLimit;
            ImGui::SameLine();
            if (ImGui::Button("Three bombs")) l.player.bombs = 3;
            if (ImGui::CollapsingHeader("Node", ImGuiTreeNodeFlags_DefaultOpen))
                ImGui::TextUnformatted(l.graph.describe(l.node).c_str());
        }
        ImGui::End();
    }
};

int run(int argc, char** argv) {
    std::string action, arg, robotFile, recordFolder;
    int autoFrames = 0;
    std::vector<std::string> roots;
    int number = 0, difficulty = -1;
    MusicDevice device = MusicDevice::SoundBlaster;
    std::string soundFont;
    bool lose = false, unhurt = false;
    uint32_t node = 0;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 < argc) return argv[++i];
            usage(argv[0]);
            std::exit(2);
        };
        if (a == "--gamedata") {
            roots.push_back(next());
        } else if (a == "--wav") {
            action = a;
            arg = next();
            robotFile = next();
        } else if (a == "--auto") {
            autoFrames = std::atoi(next().c_str());
        } else if (a == "--record") {
            recordFolder = next();
        } else if (a == "--unhurt") {
            unhurt = true;
        } else if (a == "--lose") {
            lose = true;
        } else if (a == "--ultrasound") {
            device = MusicDevice::UltraSound;
        } else if (a == "--soundfont") {
            device = MusicDevice::SoundFont;
            std::error_code none;
            soundFont = std::filesystem::absolute(next(), none).string();
        } else if (a == "--difficulty") {
            difficulty = std::clamp(std::atoi(next().c_str()), 0, 2);
        } else if (a == "--robot") {
            robotFile = next();
        } else if (a == "--playthrough" || a == "--files" || a == "--selftest") {
            action = a;
        } else if (a == "--mission" || a == "--dump" || a == "--shoot" || a == "--fly") {
            action = a;
            number = std::atoi(next().c_str());
        } else if (a == "--play") {
            action = a;
            number = std::atoi(next().c_str());
            if (i + 1 < argc && argv[i + 1][0] != '-') node = (uint32_t)std::strtoul(argv[++i], nullptr, 16);
        } else if (a == "--seg") {
            action = a;
            number = std::atoi(next().c_str());
            node = (uint32_t)std::strtoul(next().c_str(), nullptr, 0);
        } else if (a == "--standalone" || a == "--screen") {
            action = a;
            arg = next();
        } else {
            usage(argv[0]);
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }

    if (action == "--selftest") return selfTest() ? 0 : 1;

    auto p = std::make_unique<Player>();
    for (const std::string& r : roots) p->addFolder(r);
    if (!action.empty() && !p->ready()) {
        std::fprintf(stderr, "No Creature Shock files found. Say where they are with --gamedata.\n");
        return 1;
    }
    if (action == "--files") {
        std::printf("%sSHOCK.EXE: %s\n", p->data.describe().c_str(), p->program.ok() ? "yes" : "no");
        return 0;
    }
    if (action == "--dump") {
        Graph g;
        if (!g.load(p->data, number)) return 1;
        for (uint32_t at = 0; at < g.size();) {
            std::printf("%s", g.describe(at).c_str());
            while (g.valid(at) && g.at(at).op != op::End) at += 8;
            at += 8;
        }
        return 0;
    }

    if (action == "--wav") {
        if (!p->audio.setMusicDevice(device, soundFont)) {
            std::fprintf(stderr, "cannot use %s\n", device == MusicDevice::SoundFont ? soundFont.c_str() : "VOC/*.PAT");
            return 1;
        }
        return writeWav(p->audio, arg, robotFile) ? 0 : 1;
    }

    ScriptRobot robot;
    Recorder recorder;
    if (!recordFolder.empty() && !recorder.open(recordFolder)) return 1;
    AutoRobot automatic(&p->level, &p->story.inMissionMenu, autoFrames, recordFolder.empty() ? nullptr : &recorder);
    automatic.loser = lose;
    automatic.unhurt = unhurt;
    if (autoFrames > 0) {
        p->host.runHeadless(&automatic);
    } else if (!robotFile.empty()) {
        if (!robot.load(robotFile)) {
            std::fprintf(stderr, "cannot read %s\n", robotFile.c_str());
            return 1;
        }
        p->host.runHeadless(&robot);
    } else if (!p->window()) {
        return 1;
    }
    if (difficulty >= 0) p->settings.difficulty = difficulty;
    if (device != MusicDevice::SoundBlaster) p->settings.device = device;
    if (!soundFont.empty()) p->settings.soundFont = soundFont;
    p->apply();

    try {
        if (action == "--playthrough") p->story.play();
        else if (action == "--mission") p->story.mission(number);
        else if (action == "--play") p->playLevel(number, node);
        else if (action == "--shoot") p->playGallery(number - 500);
        else if (action == "--fly") p->playFlight(std::clamp(number, 1, 2) - 1);
        else if (action == "--seg") p->playSegment(number, (int)node);
        else if (action == "--standalone") p->story.video(arg);
        else if (action == "--screen" && !p->playScreen(arg)) usage(argv[0]);
        else if (action.empty() && robotFile.empty() && autoFrames == 0) p->shell();
    } catch (Quit) {
    } catch (Leave) {
    } catch (const std::runtime_error& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    p->save();
    if (!recorder.close() || !robot.ok) {
        std::fprintf(stderr, "not everything could be written\n");
        return 1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    // Built without a console of its own; text goes to the one it was started from, if any.
    if (_fileno(stdout) < 0 && AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
#endif
    return run(argc, argv);
}
