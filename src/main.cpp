// Creature Shock player.
//   creature-shock-player --gamedata <dir> [action]
//
// With no action flag the player boots into a window and the Launch menu drives
// the modes. With an action flag it runs that mode immediately (so changes can
// be dry-run headless via SDL_VIDEODRIVER=dummy). Actions:
//   --playthrough                full game: intros -> levels 1-3 -> end
//   --play <level> [startNodeHex] walk the QTE node graph interactively
//   --seg  <level> <segIdx>       seek to a segment and play it
//   --standalone <relPath>        play one stream (path relative to --gamedata)
//   --dump <level>                headless: dump the level graph (text)
//   --sprtest                     headless: sprite/palette loader self-test
//   --zonetest                    headless: crosshair zone-classifier self-test (no data)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "app.h"
#include "fmv.h"
#include "game.h"
#include "level.h"
#include "sprite.h"

namespace {

int runZoneTest() {
    struct Case {
        int x, y;
        uint32_t mask, want;
    };
    // masks are low-byte-only (activeZones ORs op & 0xff): bit0=0x101, bit1=0x102,
    // bit2=0x104, bit3=0x108, bit4=0x110, bit5=0x120, bit6=0x140. Z_ANY(0x100)=0.
    const Case cases[] = {
        {10, 100, 0x02, 0x102},   // left edge, 0x102 active
        {100, 100, 0x08, 0x108},  // center-left band, 0x108 active
        {200, 100, 0x01, 0x101},  // center-right band, 0x101 active (checked before 0x110)
        {200, 100, 0x10, 0x110},  // center-right, only 0x110 active
        {310, 100, 0x04, 0x104},  // right edge, 0x104 active
        {30, 100, 0x7f, 0},       // dead column [0x14,0x50), all active
        {250, 100, 0x7f, 0},      // dead column [0xf0,300)
        {100, 5, 0x20, 0x120},    // top corner, 0x120 active
        {100, 195, 0x40, 0x140},  // bottom corner, 0x140 active
    };
    int fail = 0;
    for (auto& c : cases) {
        uint32_t got = Level::classifyZone(c.x, c.y, c.mask);
        bool ok = got == c.want;
        if (!ok) fail++;
        std::printf("  zone(%3d,%3d, mask=0x%03x) = 0x%03x  want 0x%03x  %s\n", c.x, c.y, c.mask, got, c.want,
                    ok ? "ok" : "FAIL");
    }
    std::printf("%s (%d/%zu)\n", fail ? "FAIL" : "PASS", (int)(sizeof(cases) / sizeof(cases[0])) - fail,
                sizeof(cases) / sizeof(cases[0]));
    return fail ? 1 : 0;
}

int runSprTest(const std::string& dir) {
    struct Want {
        const char* rel;
        int w, h;
    };
    const Want want[] = {
        {"/SPR/PANEL.SPR", 127, 51},
        {"/SPR/DIR0.SPR", 25, 21},
        {"/SPR/SHIELD.SPR", 25, 21},
    };
    int fail = 0;
    Palette pal;
    bool pok = pal.load(dir + "/PAL/DEFAULT.PAL");
    std::printf("  DEFAULT.PAL load: %s\n", pok ? "ok" : "FAIL");
    if (!pok) fail++;
    for (auto& w : want) {
        Sprite s;
        bool ok = s.load(dir + w.rel) && s.w() == w.w && s.h() == w.h;
        if (!ok) fail++;
        std::printf("  %-16s %dx%d (want %dx%d) %s\n", w.rel, s.w(), s.h(), w.w, w.h, ok ? "ok" : "FAIL");
    }
    std::printf("%s\n", fail ? "FAIL" : "PASS");
    return fail ? 1 : 0;
}

int runDump(const std::string& gamedir, int level) {
    LevelPaths p = levelPaths(gamedir, level);
    Level lvl;
    if (!lvl.load(p.b32, p.pos)) {
        std::fprintf(stderr, "load failed (%s / %s)\n", p.b32.c_str(), p.pos.c_str());
        return 1;
    }
    lvl.dump();
    return 0;
}

void usage(const char* a0) {
    std::fprintf(stderr,
                 "usage: %s --gamedata <dir> [action]\n"
                 "  (no action)                   boot into the window; the Launch menu runs modes\n"
                 "  --playthrough                 full game, starts immediately\n"
                 "  --play <level> [startNodeHex] walk the QTE node graph interactively\n"
                 "  --seg  <level> <segIdx>       seek to a segment and play it\n"
                 "  --standalone <relPath>        play one stream (path relative to --gamedata)\n"
                 "  --dump <level>                dump the level graph (headless text)\n"
                 "  --sprtest                     sprite/palette loader self-test (headless)\n"
                 "  --zonetest                    zone-classifier self-test (headless, no data)\n",
                 a0);
}

}  // namespace

int main(int argc, char** argv) {
    enum class Act { None, Playthrough, Play, Seg, Standalone, Dump, SprTest, ZoneTest };
    Act act = Act::None;
    std::string gamedir, relPath;
    int level = 1, segIdx = 0;
    uint32_t startNode = 0x310;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto need = [&](const char* what) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs an argument\n", what);
                usage(argv[0]);
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--gamedata")
            gamedir = need("--gamedata");
        else if (a == "--playthrough")
            act = Act::Playthrough;
        else if (a == "--play") {
            act = Act::Play;
            level = std::atoi(need("--play"));
            if (i + 1 < argc && argv[i + 1][0] != '-') startNode = (uint32_t)std::strtoul(argv[++i], nullptr, 0);
        } else if (a == "--seg") {
            act = Act::Seg;
            level = std::atoi(need("--seg"));
            segIdx = (int)std::strtol(need("--seg"), nullptr, 0);
        } else if (a == "--standalone") {
            act = Act::Standalone;
            relPath = need("--standalone");
        } else if (a == "--dump") {
            act = Act::Dump;
            level = std::atoi(need("--dump"));
        } else if (a == "--sprtest")
            act = Act::SprTest;
        else if (a == "--zonetest")
            act = Act::ZoneTest;
        else if (a == "--help" || a == "-h") {
            usage(argv[0]);
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", a.c_str());
            usage(argv[0]);
            return 2;
        }
    }

    // The only action that needs no game data.
    if (act == Act::ZoneTest) return runZoneTest();

    if (gamedir.empty()) {
        std::fprintf(stderr, "--gamedata <dir> is required\n");
        usage(argv[0]);
        return 2;
    }

    // Headless text modes: no window.
    if (act == Act::SprTest) return runSprTest(gamedir);
    if (act == Act::Dump) return runDump(gamedir, level);

    // Everything else needs the window + ImGui.
    App app;
    if (!app.init()) return 1;

    switch (act) {
        case Act::Playthrough:
            return runPlaythrough(app, gamedir);
        case Act::Play:
            return runInteractive(app, gamedir, level, startNode);
        case Act::Seg:
            return runSegment(app, gamedir, level, segIdx);
        case Act::Standalone:
            return playStandaloneFile(app, gamedir, relPath);
        case Act::None:
        default:
            return runShell(app, gamedir);
    }
}
