#include "game.h"
#include "fmv.h"
#include "level.h"
#include "sprite.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace {

struct NodeInfo {
    int playSeg = -1;
    uint32_t activeMask = 0;
    int32_t defaultNext = -1;
    std::vector<std::pair<uint16_t, int32_t>> zones;   // {zone code, branch target}
};

NodeInfo parseNode(const Level& lvl, uint32_t nodeOff) {
    NodeInfo n;
    int32_t lastOperand = -1;
    for (uint32_t o = nodeOff; lvl.valid(o); o += 8) {
        Level::Entry e = lvl.at(o);
        if (e.isTerminator()) break;
        if (n.playSeg < 0 && (e.family() == 1 || e.family() == 3) &&
            e.param != 0xffff && e.param < (uint16_t)lvl.posCount())
            n.playSeg = e.param;
        if (e.isZone() && (e.op & 0xff) != 0)
            n.zones.emplace_back(e.op, e.operand);
        lastOperand = e.operand;
    }
    n.activeMask = lvl.activeZones(nodeOff);
    n.defaultNext = lastOperand;
    return n;
}

// Directory containing a path's file (".../CRSHOCK/LEVEL1.DAT" -> ".../CRSHOCK").
std::string dirOf(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return (s == std::string::npos) ? "." : p.substr(0, s);
}

struct Assets {
    Palette pal;
    Sprite shield, panel, bomb;
    bool haveShield = false, havePanel = false, haveBomb = false;
    int bombs = 3;   // DAT_be614 init
};

// HUD sprite positions are the exact (x,y) anchor coords from draw_hud@0x11b05.
void drawHud(uint8_t* rgba, const Assets& a) {
    if (a.havePanel) a.panel.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x13f, 0x93, a.pal);  // bottom-right frame
    if (a.haveBomb) {  // up to 3 bomb icons at x=0x107, y=0x9c/0xaa/0xb8
        const int by[3] = {0x9c, 0xaa, 0xb8};
        for (int i = 0; i < a.bombs && i < 3; i++)
            a.bomb.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x107, by[i], a.pal);
    }
}

// Play one segment. `reactionWindow` gates whether an on-zone shot actually lands
// (game model: hit registers only when rand()&0xff < window). Returns >=0 hit
// branch target, -1 no hit, -2 quit.
int playSegment(SDL_Renderer* ren, SDL_Texture* tex, SDL_AudioStream* audio, Fmv& fmv,
                const NodeInfo& node, const Assets& assets, int reactionWindow, int fps) {
    std::vector<uint8_t> rgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    const double frame_ms = 1000.0 / fps;
    Uint64 next = SDL_GetTicks();
    int hit = -1;

    while (true) {
        bool fired = false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) return -2;
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) return -2;
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT)
                fired = true;
        }
        if (!fmv.nextFrame()) break;

        auto pcm = fmv.takeAudio();
        if (audio && !pcm.empty()) SDL_PutAudioStreamData(audio, pcm.data(), (int)pcm.size());

        float mx, my;
        Uint32 btn = SDL_GetMouseState(&mx, &my);
        float lx, ly;
        SDL_RenderCoordinatesFromWindow(ren, mx, my, &lx, &ly);
        bool shield = (btn & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT)) != 0;

        if (fired && hit < 0) {
            uint32_t z = Level::classifyZone((int)lx, (int)ly, node.activeMask);
            // on-target only "lands" when the reaction window is open (target present)
            if (z && (std::rand() & 0xff) < reactionWindow) {
                for (auto& zn : node.zones)
                    if ((zn.first & 0xff) == (z & 0xff)) { hit = zn.second; break; }
            }
        }

        fmv.toRGBA(rgba.data());
        drawHud(rgba.data(), assets);
        // shield sprite composited at the crosshair while RMB held
        if (shield && assets.haveShield)
            assets.shield.blit(rgba.data(), Fmv::WIDTH, Fmv::HEIGHT, (int)lx, (int)ly, assets.pal);

        SDL_UpdateTexture(tex, nullptr, rgba.data(), Fmv::WIDTH * 4);
        SDL_RenderClear(ren);
        SDL_RenderTexture(ren, tex, nullptr, nullptr);

        // crosshair on top: amber, or blue when shielding
        if (shield) SDL_SetRenderDrawColor(ren, 0x40, 0xd0, 0xff, 0xff);
        else SDL_SetRenderDrawColor(ren, 0xff, 0xc0, 0x30, 0xff);
        SDL_RenderLine(ren, lx - 5, ly, lx + 5, ly);
        SDL_RenderLine(ren, lx, ly - 5, lx, ly + 5);

        SDL_RenderPresent(ren);

        next += (Uint64)(frame_ms + 0.5);
        Uint64 now = SDL_GetTicks();
        if (now < next) SDL_Delay((Uint32)(next - now));
        else next = now;
    }
    return hit;
}

}  // namespace

int runInteractive(const std::string& datPath, const std::string& b32Path,
                   const std::string& posPath, uint32_t startNode) {
    Level lvl;
    if (!lvl.load(b32Path, posPath)) { std::fprintf(stderr, "level load failed\n"); return 1; }
    Fmv fmv;
    if (!fmv.open(datPath)) { std::fprintf(stderr, "cannot open .DAT %s\n", datPath.c_str()); return 1; }

    // 2D assets (DEFAULT.PAL + SHIELD.SPR) live under the game dir next to the .DAT.
    Assets assets;
    std::string base = dirOf(datPath);
    assets.pal.load(base + "/PAL/DEFAULT.PAL");
    assets.haveShield = assets.shield.load(base + "/SPR/SHIELD.SPR");
    assets.havePanel = assets.panel.load(base + "/SPR/PANEL.SPR");
    assets.haveBomb = assets.bomb.load(base + "/SPR/BOMB.SPR");

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) { SDL_Log("SDL_Init: %s", SDL_GetError()); return 1; }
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
    spec.freq = 21739;
    SDL_AudioStream* audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) SDL_ResumeAudioStreamDevice(audio);

    std::srand(1);   // match the game's default rand() seed for a reproducible window
    std::vector<uint32_t> returnStack;
    uint32_t cur = startNode;
    int reactionWindow = 0xa0;   // qte_reaction_window init; grows per beat, resets on a hit
    bool quit = false;
    int guard = 0;

    while (!quit && lvl.valid(cur) && guard++ < 500) {
        NodeInfo node = parseNode(lvl, cur);
        reactionWindow += 4;   // per-beat growth (escalating chance the target is hittable)
        SDL_Log("node@0x%04x seg=%d mask=0x%02x zones=%zu window=%d default=0x%x",
                cur, node.playSeg, node.activeMask, node.zones.size(), reactionWindow, (uint32_t)node.defaultNext);

        int decision = -1;
        if (node.playSeg >= 0) {
            uint32_t off = lvl.segOffset(node.playSeg);
            if (off != 0xffffffffu && fmv.seekSegment(off))
                decision = playSegment(ren, tex, audio, fmv, node, assets, reactionWindow, fmv.fps());
        }
        if (decision == -2) { quit = true; break; }

        int32_t nextNode;
        if (decision >= 0) {
            nextNode = decision;
            reactionWindow = 0;   // window resets when a hit takes a branch
        } else if (node.defaultNext == (int32_t)0xffff || node.defaultNext == -1) {
            if (returnStack.empty()) break;
            nextNode = (int32_t)returnStack.back();
            returnStack.pop_back();
        } else {
            nextNode = node.defaultNext;
        }
        if (nextNode < 0) break;
        cur = (uint32_t)nextNode;
    }

    SDL_Log("walk ended (%d nodes visited)", guard);
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
