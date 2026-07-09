#include "game.h"
#include "fmv.h"
#include "level.h"
#include "sprite.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// Unified QTE beat-walker (rewrite 2026-07-08, replaces the first-cut walker).
// Model (read from the program, then checked on screen):
//   - A node is ONE beat. Each entry is 8 bytes {u16 op, u16 param, i32 operand}.
//   - PLAY entries (op 0x0001 / 0x0100 / 0x0300) play a segment (param) immediately
//     and default-advance to THEIR operand - this is the connective tissue the old
//     walker dropped. 0x0300 also marks the node as a fight.
//   - 0x01xx (nonzero low byte) entries are interactive zones {region, seg, branch}:
//     shoot (fight) or click (explore) the region -> branch to that zone's operand.
//   - fight vs explore is behavioral, not structural: a FIGHT runs a timer
//     and, for a pure-zone node, auto-picks a random zone; an EXPLORE node just
//     waits for a click. A node is treated as a fight if it carries any 0x03xx
//     action opcode (0x0300/0x0301/0x0302/0x0303/0x0305/0x0310).
//   - 0x0401 frames inside an attack clip deal damage unless the RMB shield is up.
//   - terminator (op 0) operand: 0xffff = RETURN (pop the return stack).
// MARKED ASSUMPTIONS (verify on screen / against run_level_qte):
//   [A1] pure-zone FIGHT auto-pick: random active zone after a growing frame window.
//   [A2] return-stack push: a taken zone-branch pushes the beat's default-next.
//   [A3] 0x0401 damage amount = the marker value; applied once per unshielded frame.

namespace {

struct Zone { uint16_t low; int seg; int32_t next; };

struct Beat {
    int playSeg = -1;          // segment the primary entry plays now (-1 = none -> hold)
    int32_t primaryNext = -1;  // default-next from the primary play entry's operand
    bool fight = false;        // carries a 0x03xx action -> timed fight; else explore (wait for click)
    uint32_t mask = 0;         // active zone mask (OR of 0x01xx low bytes)
    std::vector<Zone> zones;   // interactive options
    int32_t fallback = -1;     // 0x0004 operand (miss/timeout default)
    int32_t termNext = -1;     // terminator operand; 0xffff = RETURN
    bool shootStage = false;   // node has 0x0305 (light-gun beat; not yet implemented)
    uint16_t facing = 0;       // terminator param nibbles (on-screen facing)
};

Beat parseBeat(const Level& lvl, uint32_t off) {
    Beat b;
    for (uint32_t o = off; lvl.valid(o); o += 8) {
        Level::Entry e = lvl.at(o);
        if (e.op == 0x0000) { b.termNext = e.operand; b.facing = e.param; break; }
        bool segOk = e.param != 0xffff && e.param < (uint16_t)lvl.posCount();
        switch (e.op) {
            case 0x0001:
            case 0x0100:
                if (b.playSeg < 0 && segOk) { b.playSeg = e.param; b.primaryNext = e.operand; }
                break;
            case 0x0300:
                b.fight = true;
                if (b.playSeg < 0 && segOk) { b.playSeg = e.param; b.primaryNext = e.operand; }
                break;
            case 0x0004:
                b.fallback = e.operand;
                break;
            case 0x0305:
                b.shootStage = true; b.fight = true;
                break;
            default:
                if ((e.op >> 8) == 1 && (e.op & 0xff) != 0) {
                    b.zones.push_back({(uint16_t)(e.op & 0xff), (int)e.param, e.operand});
                    b.mask |= (e.op & 0xff);
                } else if ((e.op >> 8) == 3) {
                    b.fight = true;   // 0x0301/0x0302/0x0303/0x0310 aim/action opcodes
                }
                break;
        }
    }
    return b;
}

std::string dirOf(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return (s == std::string::npos) ? "." : p.substr(0, s);
}

struct Assets {
    Palette pal;
    Sprite shield, panel, bomb;
    Sprite dir[16];            // DIR0..DIRF = 16 frames of the animated nav marker
    bool haveShield = false, havePanel = false, haveBomb = false, haveDir = false;
    int bombs = 3;
};

// Representative screen center for a zone's low-byte region, from qte_classify_zone
// geometry (x bands 0x14/0x50/0xa0/0xef/300; y corners 9/0xbf). Kept for the pending
// hover-cursor-change work.
[[maybe_unused]] void zoneCenter(uint16_t low, int& x, int& y) {
    x = Fmv::WIDTH / 2; y = Fmv::HEIGHT / 2;
    switch (low) {
        case 0x02: x = 18;  y = 100; break;   // left
        case 0x08: x = 116; y = 100; break;   // center-left
        case 0x01: x = 196; y = 100; break;   // center-right
        case 0x10: x = 196; y = 100; break;   // center-right (alt bit)
        case 0x04: x = 300; y = 100; break;   // right
        case 0x20: x = 160; y = 14;  break;   // top
        case 0x40: x = 160; y = 184; break;   // bottom
    }
}

void drawHud(uint8_t* rgba, const Assets& a, int health, int maxHealth) {
    if (a.havePanel) a.panel.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x13f, 0x93, a.pal);
    if (a.haveBomb) {
        const int by[3] = {0x9c, 0xaa, 0xb8};
        for (int i = 0; i < a.bombs && i < 3; i++)
            a.bomb.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x107, by[i], a.pal);
    }
    // Health bar: green->red strip, bottom-left (placeholder position; the real panel
    // gauge is draw_hud@0x11b05, still TODO).
    int denom = maxHealth ? maxHealth : 1;
    int w = 60 * health / denom;
    for (int y = Fmv::HEIGHT - 6; y < Fmv::HEIGHT - 2; y++)
        for (int x = 4; x < 4 + w && x < Fmv::WIDTH; x++) {
            uint8_t* o = rgba + (y * Fmv::WIDTH + x) * 4;
            o[0] = (uint8_t)(255 - 255 * health / denom);
            o[1] = (uint8_t)(255 * health / denom);
            o[2] = 0; o[3] = 255;
        }
}

struct Ctx {
    SDL_Renderer* ren;
    SDL_Texture* tex;
    SDL_AudioStream* audio;
    Fmv* fmv;
    const Assets* assets;
    int fps;
    int* health;
    int maxHealth;
};

enum class Outcome { EndOfClip, ZoneHit, Quit };
struct Result { Outcome outcome = Outcome::EndOfClip; int zoneIdx = -1; };

// Is (px,py) inside the 0x0400 target's 1bpp silhouette mask? = a hit on the monster.
bool targetHit(const Fmv::Target& t, int px, int py) {
    if (!t.valid || t.mask.empty()) return false;
    int lx = px - t.x, ly = py - t.y;
    if (lx < 0 || ly < 0 || lx >= t.w || ly >= t.h) return false;
    int bpr = t.w / 8;
    int idx = ly * bpr + (lx >> 3);
    if (idx < 0 || idx >= (int)t.mask.size()) return false;
    return (t.mask[idx] & (0x80 >> (lx & 7))) != 0;
}

// Composite + present one frame (video already decoded into fmv). Red-washes 0x0401
// damage frames; draws HUD, shield sprite, crosshair.
void present(Ctx& c, std::vector<uint8_t>& rgba, const Beat& b, int tick, float lx, float ly,
             bool shield, bool dmgFrame) {
    c.fmv->toRGBA(rgba.data());
    if (dmgFrame)
        for (int i = 0; i < Fmv::WIDTH * Fmv::HEIGHT; i++) {
            uint8_t* o = rgba.data() + i * 4;
            o[0] = (uint8_t)(128 + o[0] / 2); o[1] /= 4; o[2] /= 4;
        }
    drawHud(rgba.data(), *c.assets, *c.health, c.maxHealth);
    // DEBUG overlay: green-tint every pixel that qte_classify_zone would register as a
    // hit for this node's active mask = the exact hittable target region(s). Lets us
    // validate zone geometry against where the on-screen target actually is.
    if (b.mask)
        for (int y = 0; y < Fmv::HEIGHT; y++)
            for (int x = 0; x < Fmv::WIDTH; x++)
                if (Level::classifyZone(x, y, b.mask)) {
                    uint8_t* o = rgba.data() + (y * Fmv::WIDTH + x) * 4;
                    o[1] = (uint8_t)(o[1] / 2 + 128);   // boost green, keep image visible
                }
    // 0x0400 shootable target: magenta silhouette overlay (validate it tracks the monster).
    const Fmv::Target& t = c.fmv->target();
    if (t.valid && !t.mask.empty()) {
        int bpr = t.w / 8;
        for (int r = 0; r < t.h; r++)
            for (int col = 0; col < t.w; col++) {
                int idx = r * bpr + (col >> 3);
                if (idx >= (int)t.mask.size()) break;
                if (t.mask[idx] & (0x80 >> (col & 7))) {
                    int px = t.x + col, py = t.y + r;
                    if (px >= 0 && px < Fmv::WIDTH && py >= 0 && py < Fmv::HEIGHT) {
                        uint8_t* o = rgba.data() + (py * Fmv::WIDTH + px) * 4;
                        o[0] = (uint8_t)(o[0] / 2 + 128); o[2] = (uint8_t)(o[2] / 2 + 128); o[1] /= 2;
                    }
                }
            }
    }
    if (shield && c.assets->haveShield)
        c.assets->shield.blit(rgba.data(), Fmv::WIDTH, Fmv::HEIGHT, (int)lx, (int)ly, c.assets->pal);
    SDL_UpdateTexture(c.tex, nullptr, rgba.data(), Fmv::WIDTH * 4);
    SDL_RenderClear(c.ren);
    SDL_RenderTexture(c.ren, c.tex, nullptr, nullptr);
    uint32_t overZone = b.mask ? Level::classifyZone((int)lx, (int)ly, b.mask) : 0;
    if (shield) SDL_SetRenderDrawColor(c.ren, 0x40, 0xd0, 0xff, 0xff);          // blue: shielding
    else if (overZone) SDL_SetRenderDrawColor(c.ren, 0x40, 0xff, 0x40, 0xff);   // green: over a clickable zone
    else SDL_SetRenderDrawColor(c.ren, 0xff, 0xc0, 0x30, 0xff);                 // amber: default
    SDL_RenderLine(c.ren, lx - 5, ly, lx + 5, ly);
    SDL_RenderLine(c.ren, lx, ly - 5, lx, ly + 5);
    SDL_RenderPresent(c.ren);
}

// Poll input; fills crosshair (logical coords) + shield, returns whether LMB fired.
bool pollInput(Ctx& c, float& lx, float& ly, bool& shield, bool& quit) {
    bool fired = false;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT) quit = true;
        else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) quit = true;
        else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) fired = true;
    }
    float mx, my;
    Uint32 btn = SDL_GetMouseState(&mx, &my);
    SDL_RenderCoordinatesFromWindow(c.ren, mx, my, &lx, &ly);
    shield = (btn & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT)) != 0;
    return fired;
}

void pace(Uint64& next, double frame_ms) {
    next += (Uint64)(frame_ms + 0.5);
    Uint64 now = SDL_GetTicks();
    if (now < next) SDL_Delay((Uint32)(next - now));
    else next = now;
}

// Play the beat's primary clip to EOF. During it: aim+fire resolves a zone hit
// (fight: gated by the growing reaction window; explore: any on-zone click lands),
// RMB shields, and 0x0401 frames deal damage while unshielded.
Result playClip(Ctx& c, const Beat& b, bool navAllowed) {
    std::vector<uint8_t> rgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    const double frame_ms = 1000.0 / c.fps;
    Uint64 next = SDL_GetTicks();
    Result r;
    int hitZone = -1;
    int tick = 0;

    while (true) {
        float lx = 160, ly = 100; bool shield = false, quit = false;
        bool fired = pollInput(c, lx, ly, shield, quit);
        if (quit) { r.outcome = Outcome::Quit; return r; }
        if (!c.fmv->nextFrame()) break;

        auto pcm = c.fmv->takeAudio();
        if (c.audio && !pcm.empty()) SDL_PutAudioStreamData(c.audio, pcm.data(), (int)pcm.size());

        int marker = c.fmv->marker0401();      // 0x0401 damage frame
        bool dmgFrame = marker >= 0;
        if (dmgFrame && !shield) { *c.health -= (marker > 0 ? marker : 1); if (*c.health < 0) *c.health = 0; }

        // Shoot-the-monster takes PRIORITY over navigation: a click on the 0x0400
        // target is a shot (never diverts you to a nav zone). Otherwise a click QUEUES
        // a nav zone (last valid click wins), applied at the segment's END - not mid-clip
        // (The game queues the click and changes sequence when the clip finishes).
        if (fired) {
            if (targetHit(c.fmv->target(), (int)lx, (int)ly)) {
                SDL_Log("  monster HIT (crosshair %d,%d in 0x0400 target)", (int)lx, (int)ly);
                // effect (which 0x0300 branch a hit triggers) TBD - validating hitbox first.
            } else if (navAllowed && !b.zones.empty()) {   // nav only from a stable (looping) node
                uint32_t z = Level::classifyZone((int)lx, (int)ly, b.mask);
                if (z)
                    for (size_t i = 0; i < b.zones.size(); i++)
                        if ((b.zones[i].low & 0xff) == (z & 0xff)) { hitZone = (int)i; break; }
            }
        }

        present(c, rgba, b, tick++, lx, ly, shield, dmgFrame);
        pace(next, frame_ms);
    }
    if (hitZone >= 0) { r.outcome = Outcome::ZoneHit; r.zoneIdx = hitZone; }
    return r;
}

// Pure-zone node with no primary clip. EXPLORE: hold the last frame, wait for a click
// on an active zone. FIGHT [A1]: grow a window; player may shoot, else auto-pick a
// random active zone when the window fires.
Result holdForChoice(Ctx& c, const Beat& b, int& reactionWindow) {
    std::vector<uint8_t> rgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    const double frame_ms = 1000.0 / c.fps;
    Uint64 next = SDL_GetTicks();
    Result r;
    int tick = 0;

    while (true) {
        float lx = 160, ly = 100; bool shield = false, quit = false;
        bool fired = pollInput(c, lx, ly, shield, quit);
        if (quit) { r.outcome = Outcome::Quit; return r; }

        if (fired && !b.zones.empty()) {
            uint32_t z = Level::classifyZone((int)lx, (int)ly, b.mask);
            if (z)
                for (size_t i = 0; i < b.zones.size(); i++)
                    if ((b.zones[i].low & 0xff) == (z & 0xff)) {
                        r.outcome = Outcome::ZoneHit; r.zoneIdx = (int)i; return r;
                    }
        }
        if (b.fight && !b.zones.empty()) {          // [A1] auto-pick on the timer
            reactionWindow += 2;
            if ((std::rand() & 0xff) < reactionWindow) {
                r.outcome = Outcome::ZoneHit; r.zoneIdx = std::rand() % (int)b.zones.size();
                return r;
            }
        }
        present(c, rgba, b, tick++, lx, ly, shield, false);
        pace(next, frame_ms);
    }
}

}  // namespace

int runInteractive(const std::string& datPath, const std::string& b32Path,
                   const std::string& posPath, uint32_t startNode) {
    Level lvl;
    if (!lvl.load(b32Path, posPath)) { std::fprintf(stderr, "level load failed\n"); return 1; }
    Fmv fmv;
    if (!fmv.open(datPath)) { std::fprintf(stderr, "cannot open .DAT %s\n", datPath.c_str()); return 1; }

    Assets assets;
    std::string base = dirOf(datPath);
    assets.pal.load(base + "/PAL/DEFAULT.PAL");
    assets.haveShield = assets.shield.load(base + "/SPR/SHIELD.SPR");
    assets.havePanel = assets.panel.load(base + "/SPR/PANEL.SPR");
    assets.haveBomb = assets.bomb.load(base + "/SPR/BOMB.SPR");
    bool allDir = true;
    for (int i = 0; i < 16; i++) {
        char nm[32]; std::snprintf(nm, sizeof nm, "/SPR/DIR%X.SPR", i);
        allDir &= assets.dir[i].load(base + nm);
    }
    assets.haveDir = allDir;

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

    std::srand(1);   // match the game's default rand() seed for reproducibility
    int maxHealth = 70, health = 70;   // NORMAL difficulty (player_health init @0xbe610)
    std::vector<uint32_t> returnStack;
    Ctx c{ren, tex, audio, &fmv, &assets, fmv.fps(), &health, maxHealth};

    uint32_t cur = startNode;
    int reactionWindow = 0xa0;
    bool quit = false;
    int guard = 0;

    while (!quit && lvl.valid(cur) && guard++ < 2000) {
        Beat b = parseBeat(lvl, cur);
        c.fps = fmv.fps();
        SDL_Log("beat@0x%04x %s seg=%d zones=%zu mask=0x%02x prim=0x%x fall=0x%x term=0x%x hp=%d%s",
                cur, b.fight ? "FIGHT" : "explore", b.playSeg, b.zones.size(), b.mask,
                (uint32_t)b.primaryNext, (uint32_t)b.fallback, (uint32_t)b.termNext, health,
                b.shootStage ? " [0x305 shoot-stage: stubbed]" : "");

        // Nav is ALWAYS allowed during a clip: clicking a zone during an attack is the
        // ESCAPE (dodge before the hit lands); NOT clicking in time is punished by the
        // unavoidable follow-up attack. (Blocking mid-attack nav was
        // backwards.) The remaining wrong-transition-clip case is a separate issue.
        bool navAllowed = true;
        Result res;
        if (b.playSeg >= 0) {
            uint32_t off = lvl.segOffset(b.playSeg);
            if (off != 0xffffffffu && fmv.seekSegment(off)) res = playClip(c, b, navAllowed);
        } else if (!b.zones.empty()) {
            res = holdForChoice(c, b, reactionWindow);
        }  // else: empty node (actions only) -> EndOfClip, just advance

        if (res.outcome == Outcome::Quit) break;
        if (health <= 0) { SDL_Log("player died @beat 0x%04x", cur); break; }

        int32_t nextNode;
        if (res.outcome == Outcome::ZoneHit) {
            const Zone& z = b.zones[res.zoneIdx];
            reactionWindow = 0;
            if (b.primaryNext >= 0 && (uint32_t)b.primaryNext != 0xffff)
                returnStack.push_back((uint32_t)b.primaryNext);   // [A2] push default-next on a branch
            // Play the zone's own segment as the navigation TRANSITION, then arrive at its
            // target. (Restored: nav needs this; the earlier spurious-segment issue was
            // shoot-clicks diverting to a nav zone, now fixed by monster-shot priority.)
            if (z.seg >= 0 && z.seg != 0xffff && z.seg < lvl.posCount()) {
                uint32_t so = lvl.segOffset(z.seg);
                if (so != 0xffffffffu && fmv.seekSegment(so)) {
                    Beat lin;   // transition plays uninterrupted (no zones, no fight)
                    playClip(c, lin, false);
                }
            }
            nextNode = z.next;
        } else {
            reactionWindow += 4;
            int32_t def = (b.primaryNext >= 0) ? b.primaryNext
                        : (b.fallback >= 0) ? b.fallback : b.termNext;
            if (def == (int32_t)0xffff || def < 0) {
                if (returnStack.empty()) { SDL_Log("walk complete (return stack empty)"); break; }
                nextNode = (int32_t)returnStack.back(); returnStack.pop_back();
            } else {
                nextNode = def;
            }
        }
        if (nextNode == (int32_t)0xffff || nextNode < 0) {
            if (returnStack.empty()) break;
            nextNode = (int32_t)returnStack.back(); returnStack.pop_back();
        }
        cur = (uint32_t)nextNode;
    }

    SDL_Log("walk ended (%d beats, hp=%d)", guard, health);
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
