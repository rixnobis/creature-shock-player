// Creature Shock player.
//   crshock_player <file.avs|file.dat>                       play a standalone stream
//   crshock_player --dump <_LEVn.B32> <LEVELn.POS>           headless: dump the level graph
//   crshock_player --seg  <LEVELn.DAT> <LEVELn.POS> <idx>    seek to segment idx, play it
//   crshock_player --play <LEVELn.DAT> <_LEVn.B32> <LEVELn.POS> [startNodeHex]
//                                                            walk the QTE node graph interactively
//   crshock_player --playthrough <CRSHOCK_dir>               full game: intros -> levels 1-3 -> end
//   crshock_player --sprtest <CRSHOCK_dir>                   sprite/palette loader self-test
//   crshock_player --zonetest                                crosshair zone-classifier self-test
//
// Foundation for the QTE engine: milestone 1 = FMV playback; this adds .DAT
// segment seek + the .B32/.POS sequencer spine (Level). Input/HUD layers next.
#include "fmv.h"
#include "level.h"
#include "game.h"
#include "sprite.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstring>
#include <vector>

// Run the SDL window loop presenting an already-primed Fmv until EOF or quit.
static int playLoop(Fmv& fmv) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return 1;
    }
    const int scale = 3;
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    if (!SDL_CreateWindowAndRenderer("Creature Shock", Fmv::WIDTH * scale, Fmv::HEIGHT * scale,
                                     SDL_WINDOW_RESIZABLE, &win, &ren)) {
        SDL_Log("CreateWindowAndRenderer: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderLogicalPresentation(ren, Fmv::WIDTH, Fmv::HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                         Fmv::WIDTH, Fmv::HEIGHT);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);

    SDL_AudioSpec spec = {};
    spec.format = SDL_AUDIO_U8;
    spec.channels = 1;
    spec.freq = fmv.sampleRate();   // from the VOC time constant (22222 Hz in practice)
    SDL_AudioStream* audio =
        SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) SDL_ResumeAudioStreamDevice(audio);

    std::vector<uint8_t> rgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    const double frame_ms = 1000.0 / fmv.fps();
    Uint64 next = SDL_GetTicks();
    bool running = true;
    unsigned long frames = 0;

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) running = false;
        }
        if (!running) break;
        if (!fmv.nextFrame()) break;
        frames++;

        auto pcm = fmv.takeAudio();
        if (audio && !pcm.empty()) {
            if (spec.freq != fmv.sampleRate()) {   // VOC TC changed: retune the stream input
                spec.freq = fmv.sampleRate();
                SDL_SetAudioStreamFormat(audio, &spec, nullptr);
            }
            SDL_PutAudioStreamData(audio, pcm.data(), (int)pcm.size());
        }

        fmv.toRGBA(rgba.data());
        if (fmv.marker0401() >= 0) {   // frame carries a 0x0401 marker: red-wash it for correlation
            for (int i = 0; i < Fmv::WIDTH * Fmv::HEIGHT; i++) {
                uint8_t* o = rgba.data() + i * 4;
                o[0] = (uint8_t)(128 + o[0] / 2);   // push red up
                o[1] /= 4;                           // knock green/blue down
                o[2] /= 4;
            }
            SDL_Log("  >> 0x0401 marker=%d on frame %lu", fmv.marker0401(), frames);
        }
        SDL_UpdateTexture(tex, nullptr, rgba.data(), Fmv::WIDTH * 4);
        SDL_RenderClear(ren);
        SDL_RenderTexture(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);

        next += (Uint64)(frame_ms + 0.5);
        Uint64 now = SDL_GetTicks();
        if (now < next) SDL_Delay((Uint32)(next - now));
        else next = now;
    }

    SDL_Log("played %lu frames (%s)", frames, fmv.eof() ? "reached EOF" : "user quit");
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "--zonetest") == 0) {
        struct Case { int x, y; uint32_t mask, want; };
        // masks are low-byte-only (activeZones ORs op & 0xff): bit0=0x101, bit1=0x102,
        // bit2=0x104, bit3=0x108, bit4=0x110, bit5=0x120, bit6=0x140. Z_ANY(0x100)=0.
        const Case cases[] = {
            {10, 100, 0x02, 0x102},    // left edge, 0x102 active
            {100, 100, 0x08, 0x108},   // center-left band, 0x108 active
            {200, 100, 0x01, 0x101},   // center-right band, 0x101 active (checked before 0x110)
            {200, 100, 0x10, 0x110},   // center-right, only 0x110 active
            {310, 100, 0x04, 0x104},   // right edge, 0x104 active
            {30, 100, 0x7f, 0},        // dead column [0x14,0x50), all active
            {250, 100, 0x7f, 0},       // dead column [0xf0,300)
            {100, 5, 0x20, 0x120},     // top corner, 0x120 active
            {100, 195, 0x40, 0x140},   // bottom corner, 0x140 active
        };
        int fail = 0;
        for (auto& c : cases) {
            uint32_t got = Level::classifyZone(c.x, c.y, c.mask);
            bool ok = got == c.want;
            if (!ok) fail++;
            std::printf("  zone(%3d,%3d, mask=0x%03x) = 0x%03x  want 0x%03x  %s\n",
                        c.x, c.y, c.mask, got, c.want, ok ? "ok" : "FAIL");
        }
        std::printf("%s (%d/%zu)\n", fail ? "FAIL" : "PASS", (int)(sizeof(cases)/sizeof(cases[0])) - fail,
                    sizeof(cases) / sizeof(cases[0]));
        return fail ? 1 : 0;
    }

    if (argc >= 3 && std::strcmp(argv[1], "--sprtest") == 0) {
        // --sprtest <CRSHOCK_dir> : load known assets, check byte-verified dimensions
        std::string dir = argv[2];
        struct Want { const char* rel; int w, h; };
        const Want want[] = {
            {"/SPR/PANEL.SPR", 127, 51}, {"/SPR/DIR0.SPR", 25, 21}, {"/SPR/SHIELD.SPR", 25, 21},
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

    if (argc >= 3 && std::strcmp(argv[1], "--playthrough") == 0) {
        // --playthrough <CRSHOCK game dir>: intro cutscenes -> levels 1..3 -> end.
        return runPlaythrough(argv[2]);
    }
    if (argc >= 5 && std::strcmp(argv[1], "--play") == 0) {
        // --play <LEVELn.DAT> <_LEVn.B32> <LEVELn.POS> [startNodeHex]
        uint32_t start = (argc >= 6) ? (uint32_t)std::strtoul(argv[5], nullptr, 0) : 0x310;
        return runInteractive(argv[2], argv[3], argv[4], start);
    }

    if (argc >= 4 && std::strcmp(argv[1], "--dump") == 0) {
        Level lvl;
        if (!lvl.load(argv[2], argv[3])) { std::fprintf(stderr, "load failed\n"); return 1; }
        lvl.dump();
        return 0;
    }

    if (argc >= 5 && std::strcmp(argv[1], "--seg") == 0) {
        int idx = (int)std::strtol(argv[4], nullptr, 0);   // base 0: accepts 0x.. hex or decimal
        // Resolve the segment's byte offset from the .POS table (u32 at idx*4).
        FILE* pf = std::fopen(argv[3], "rb");
        if (!pf) { std::fprintf(stderr, "cannot open .POS %s\n", argv[3]); return 1; }
        std::fseek(pf, (long)idx * 4, SEEK_SET);
        uint8_t b[4];
        uint32_t off = 0xffffffff;
        if (std::fread(b, 1, 4, pf) == 4)
            off = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
        std::fclose(pf);
        if (off == 0xffffffff) { std::fprintf(stderr, "segment %d has no offset (0xffffffff)\n", idx); return 1; }

        Fmv fmv;
        if (!fmv.open(argv[2])) { std::fprintf(stderr, "cannot open .DAT %s\n", argv[2]); return 1; }
        if (!fmv.seekSegment(off)) {
            std::fprintf(stderr, "seek to segment %d @0x%x failed (bad magic there?)\n", idx, off);
            return 1;
        }
        SDL_Log("playing segment %d @0x%x of %s", idx, off, argv[2]);
        return playLoop(fmv);
    }

    if (argc < 2) {
        std::fprintf(stderr,
            "usage:\n"
            "  %s <file.avs|file.dat>                                  play a standalone stream\n"
            "  %s --dump <_LEVn.B32> <LEVELn.POS>                      dump the level graph (headless)\n"
            "  %s --seg  <LEVELn.DAT> <LEVELn.POS> <segIdx>            seek to a segment and play it\n"
            "  %s --play <LEVELn.DAT> <_LEVn.B32> <LEVELn.POS> [startNodeHex]\n"
            "                                                          walk the QTE node graph interactively\n"
            "  %s --playthrough <CRSHOCK_dir>                          full game start to finish\n"
            "  %s --sprtest <CRSHOCK_dir>                              sprite/palette loader self-test\n"
            "  %s --zonetest                                           crosshair zone-classifier self-test\n",
            argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0]);
        return 2;
    }

    Fmv fmv;
    if (!fmv.open(argv[1])) {
        std::fprintf(stderr, "failed to open/parse %s (bad magic or missing file)\n", argv[1]);
        return 1;
    }
    return playLoop(fmv);
}
