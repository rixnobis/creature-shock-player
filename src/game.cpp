#include "game.h"
#include "fmv.h"
#include "level.h"
#include "sprite.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// QTE walker, rewrite #2 (2026-07-09): faithful port of the MEASURED run_level_qte VM
// (SHOCK.LE Ghidra v8 - scan jumptable @0x12bf9 recovered + block write-perms fixed;
// all 36 opcodes read).
//
// Beat = SCAN all entries of the current node, selecting AT MOST ONE:
//   0x0001/0x0100   select unconditionally (0x0001 = NON-interactive cutscene beat:
//                   a click after frame 11 ends the clip early)
//   0x01xx (bit)    select if the QUEUED nav click's zone == bit
//   0x0300          select the entry with the LOWEST play count (attack VARIETY picker)
//   0x0301/0x0303   select if player health == 0 (death branches live IN the graph)
//   0x0304          select + outcome=1 (fail terminal; its clip still plays)
//   0x0302/0x0314   select if a monster was killed (any target)
//   0x0310..0x0313  select if monster target N was killed
//   0x0605          select if the beat timer expired
// then ACT on the selection: play seg=param, chain node=operand (0xffff = return node),
// with a rand-gated AMBUSH substitution check first (0x0607/0x0608 hooks).
// Side-effect ops (scan, no selection): 0x0003 level terminator, 0x0004 VOC,
// 0x0200-0x0205 monster health/dmg/threshold regs, 0x0600-0x0602 flags VM,
// 0x0604 timer, 0x0606 pickup, 0x0607/0x0608 ambush hook registration,
// 0x0305 shoot stage (SKIPPED by design - chain through its operand).
//
// Player damage (per frame, from qte_frame_pre_cb): 0x0401 marker value unless the
// RMB shield is up (shield costs 1 ammo/frame); health CLAMPS at 0 - death is never
// an abort, the graph's 0x0301 entries carry the outro (interact-while-dead is native).
// Monster kill (measured): shot -> health -= dmg; health <= threshold -> END CLIP NOW
// + latch killed index; the next scan takes the 0x031x death entry.
//
// Known deliberate gaps vs the game (logged where they trigger):
//   - 0x0311..0x0313 multi-target kills: we hit-test the single 0x0400 mask -> idx 0.
//   - Cursor frames 16-19 (up/down zones) come from a sprite set we haven't mapped;
//     DIR0-F only for now. Zone->frame compass mapping is measured (qte_frame_input).
//   - The "zones display only in the clip's last 25 frames" rule needs the segment
//     frame count (be484); Fmv doesn't expose it yet.
//   - 0x0004 VOCs and all audio SFX: logged, not played.

namespace {

std::string dirOf(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return (s == std::string::npos) ? "." : p.substr(0, s);
}

struct Assets {
    Palette pal;
    Sprite shield, panel, bomb;
    Sprite blast[4];           // BLAST1-4.SPR: shot impact animation, frames 1..4
    Sprite dir[16];            // DIR0..DIRF: nav cursor compass/spin frames
    bool haveShield = false, havePanel = false, haveBomb = false, haveDir = false,
         haveBlast = false;
    int bombs = 3;
};

// Measured zone -> cursor compass frame (qte_frame_input@0x111db). 0x120/0x140 use
// frames 16-19 from a second sprite set (not yet mapped) -> approximate with 0/8.
int zoneCursorFrame(uint32_t zone) {
    switch (zone) {
        case 0x101: return 0;
        case 0x110: return 2;
        case 0x104: return 4;
        case 0x102: return 12;
        case 0x108: return 14;
        case 0x120: return 0;    // TODO frames 16/17 (up)
        case 0x140: return 8;    // TODO frames 18/19 (down)
    }
    return -1;
}

struct GameState {
    int health = 70, maxHealth = 70;
    int ammo = 32, ammoMax = 32;
    // Monster combat registers (0x0200/0x0201/0x0202; bdf6c/bdf5c/bdf4c).
    int mHealth[4] = {0, 0, 0, 0};
    int mDmg[4] = {0, 0, 0, 0};
    int mThresh[4] = {0xff, 0xff, 0xff, 0xff};
    bool aimActive = false;      // be624
    bool sharedPool = true;      // be440 == 0 -> all shots land on pool 0
    int monsterKilled = -1;      // be480: latched killed target, cleared per segment
    // Graph state.
    std::vector<uint16_t> flags;      // level_flags @0xbcefc (0x0600-0x0602 VM)
    std::vector<uint16_t> playCount;  // level_hit_counts @0xbc8fc (0x0300 variety)
    struct Hook { int kind, trigSeg, substSeg, useCount; int32_t jump, retOperand; };
    std::vector<Hook> hooks;          // shot_hotspot_table (0x0607/0x0608 ambushes)
    int reactionWindow = 0xa0;        // qte_reaction_window: gates AMBUSHES (not hits)
    int beatTimer = 0;                // local_48 (0x0604/0x0605)
    // Level termination (0x0003 / outcome).
    int levelNum = 1;
    bool endgameArmed = false;        // be418
    int endgameCountdown = 0;         // be41c (per-frame)
    int outcome = 0;                  // 0 running, -1 complete, 1 fail, 2 out-of-time
    // Nav click queue (be620/be63c/be638 -> classified at consume time).
    uint32_t queuedZone = 0;          // 0x100|bit, or 0 = none
    // Cursor animation (DAT_7225a).
    int cursorFrame = 0;
};

void drawHud(uint8_t* rgba, const Assets& a, const GameState& g) {
    if (a.havePanel) a.panel.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x13f, 0x93, a.pal);
    if (a.haveBomb) {
        const int by[3] = {0x9c, 0xaa, 0xb8};
        for (int i = 0; i < a.bombs && i < 3; i++)
            a.bomb.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x107, by[i], a.pal);
    }
    // Placeholder gauges (real panel layout = draw_hud@0x11b05, next pass): health
    // bottom-left, ammo bottom-right, endgame countdown top-center when armed.
    int denom = g.maxHealth ? g.maxHealth : 1;
    int w = 60 * g.health / denom;
    for (int y = Fmv::HEIGHT - 6; y < Fmv::HEIGHT - 2; y++)
        for (int x = 4; x < 4 + w && x < Fmv::WIDTH; x++) {
            uint8_t* o = rgba + (y * Fmv::WIDTH + x) * 4;
            o[0] = (uint8_t)(255 - 255 * g.health / denom);
            o[1] = (uint8_t)(255 * g.health / denom);
            o[2] = 0; o[3] = 255;
        }
    int aw = g.ammoMax ? 40 * g.ammo / g.ammoMax : 0;
    for (int y = Fmv::HEIGHT - 6; y < Fmv::HEIGHT - 2; y++)
        for (int x = Fmv::WIDTH - 44; x < Fmv::WIDTH - 44 + aw; x++) {
            uint8_t* o = rgba + (y * Fmv::WIDTH + x) * 4;
            o[0] = 0xd0; o[1] = 0xd0; o[2] = 0x30; o[3] = 255;
        }
    if (g.endgameArmed) {
        int cw = g.endgameCountdown / 64;   // 9999 frames -> ~156px shrinking strip
        for (int y = 2; y < 5; y++)
            for (int x = (Fmv::WIDTH - cw) / 2; x < (Fmv::WIDTH + cw) / 2; x++) {
                uint8_t* o = rgba + (y * Fmv::WIDTH + x) * 4;
                o[0] = 255; o[1] = 60; o[2] = 60; o[3] = 255;
            }
    }
}

struct Ctx {
    SDL_Renderer* ren;
    SDL_Texture* tex;
    SDL_AudioStream* audio;
    Fmv* fmv;
    const Assets* assets;
    const Level* lvl;
    int fps;
    GameState* g;
};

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

// Step the DIR cursor one frame toward its target (shortest way around, &0xf ring),
// or keep spinning when idle - measured behavior from qte_frame_input.
void stepCursor(GameState& g, uint32_t zoneUnderCursor) {
    int want = zoneUnderCursor ? zoneCursorFrame(zoneUnderCursor) : -1;
    if (want < 0) { g.cursorFrame = (g.cursorFrame + 1) & 0xf; return; }
    if (g.cursorFrame == want) return;
    int fwd = (want - g.cursorFrame) & 0xf, back = (g.cursorFrame - want) & 0xf;
    g.cursorFrame = (back < fwd) ? ((g.cursorFrame - 1) & 0xf) : ((g.cursorFrame + 1) & 0xf);
}

// Composite + present one frame. Draws damage wash, HUD, debug overlays, shield,
// blast animation, and the sprite cursor (DIR compass/spin over the video).
void present(Ctx& c, std::vector<uint8_t>& rgba, uint32_t mask, float lx, float ly,
             bool shield, bool dmgFrame, int blastFrame, int blastX, int blastY) {
    c.fmv->toRGBA(rgba.data());
    if (dmgFrame)
        for (int i = 0; i < Fmv::WIDTH * Fmv::HEIGHT; i++) {
            uint8_t* o = rgba.data() + i * 4;
            o[0] = (uint8_t)(128 + o[0] / 2); o[1] /= 4; o[2] /= 4;
        }
    drawHud(rgba.data(), *c.assets, *c.g);
    // DEBUG: green-tint the active zone regions; magenta the 0x0400 silhouette.
    if (mask)
        for (int y = 0; y < Fmv::HEIGHT; y++)
            for (int x = 0; x < Fmv::WIDTH; x++)
                if (Level::classifyZone(x, y, mask)) {
                    uint8_t* o = rgba.data() + (y * Fmv::WIDTH + x) * 4;
                    o[1] = (uint8_t)(o[1] / 2 + 128);
                }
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
    if (blastFrame >= 1 && blastFrame <= 4 && c.assets->haveBlast)
        c.assets->blast[blastFrame - 1].blit(rgba.data(), Fmv::WIDTH, Fmv::HEIGHT,
                                             blastX, blastY, c.assets->pal);
    // Cursor: shield sprite while shielding, else the DIR compass/spin sprite.
    if (shield && c.assets->haveShield)
        c.assets->shield.blit(rgba.data(), Fmv::WIDTH, Fmv::HEIGHT, (int)lx, (int)ly, c.assets->pal);
    else if (c.assets->haveDir)
        c.assets->dir[c.g->cursorFrame & 0xf].blit(rgba.data(), Fmv::WIDTH, Fmv::HEIGHT,
                                                   (int)lx, (int)ly, c.assets->pal);
    SDL_UpdateTexture(c.tex, nullptr, rgba.data(), Fmv::WIDTH * 4);
    SDL_RenderClear(c.ren);
    SDL_RenderTexture(c.ren, c.tex, nullptr, nullptr);
    if (!c.assets->haveDir && !shield) {   // fallback crosshair if sprites missing
        SDL_SetRenderDrawColor(c.ren, 0xff, 0xc0, 0x30, 0xff);
        SDL_RenderLine(c.ren, lx - 5, ly, lx + 5, ly);
        SDL_RenderLine(c.ren, lx, ly - 5, lx, ly + 5);
    }
    SDL_RenderPresent(c.ren);
}

bool pollInput(Ctx& c, float& lx, float& ly, bool& shieldHeld, bool& quit) {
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
    shieldHeld = (btn & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT)) != 0;
    return fired;
}

void pace(Uint64& next, double frame_ms) {
    next += (Uint64)(frame_ms + 0.5);
    Uint64 now = SDL_GetTicks();
    if (now < next) SDL_Delay((Uint32)(next - now));
    else next = now;
}

enum class ClipEnd { Eof, MonsterKilled, Skipped, Quit };

// Play one segment to EOF with the full per-frame model (qte_frame_pre_cb +
// qte_frame_input): damage/shield/ammo, monster shots + kill-abort, nav click
// queuing, cutscene skip, cursor animation, endgame countdown.
ClipEnd playClip(Ctx& c, uint32_t mask, bool interactive) {
    std::vector<uint8_t> rgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    const double frame_ms = 1000.0 / c.fps;
    Uint64 next = SDL_GetTicks();
    GameState& g = *c.g;
    int frame = 0;
    int blastFrame = 0, blastX = 0, blastY = 0;

    while (true) {
        float lx = 160, ly = 100; bool shieldHeld = false, quit = false;
        bool fired = pollInput(c, lx, ly, shieldHeld, quit);
        if (quit) return ClipEnd::Quit;
        if (!c.fmv->nextFrame()) break;
        frame++;

        auto pcm = c.fmv->takeAudio();
        if (c.audio && !pcm.empty()) {
            SDL_AudioSpec in = {};
            in.format = SDL_AUDIO_U8; in.channels = 1; in.freq = c.fmv->sampleRate();
            SDL_SetAudioStreamFormat(c.audio, &in, nullptr);   // retunes if the VOC TC changed
            SDL_PutAudioStreamData(c.audio, pcm.data(), (int)pcm.size());
        }

        if (g.endgameArmed && g.endgameCountdown > 0) g.endgameCountdown--;

        // Shield: active while RMB held AND ammo lasts; costs 1 ammo per frame.
        bool shield = shieldHeld && g.ammo > 0;
        if (shield) g.ammo--;

        // 0x0401 incoming damage: shield absorbs entirely; else health -= value,
        // CLAMPED at 0 (no abort, no game over - the graph's 0x0301 entries decide).
        int marker = c.fmv->marker0401();
        bool dmgFrame = marker >= 0;
        if (dmgFrame && !shield) {
            g.health -= (marker > 0 ? marker : 1);
            if (g.health < 0) g.health = 0;
        }

        if (fired && !shield) {
            if (!interactive) {
                // Cutscene beat (0x0001/0x0304): a click after frame 11 skips the clip.
                if (frame > 11) { SDL_Log("  cutscene skipped @frame %d", frame); return ClipEnd::Skipped; }
            } else if (g.aimActive && targetHit(c.fmv->target(), (int)lx, (int)ly)) {
                // Monster shot: 4 ammo; damage the pool; threshold -> IMMEDIATE clip cut.
                if (g.ammo > 1) {
                    g.ammo -= 4; if (g.ammo < 0) g.ammo = 0;
                    blastFrame = 1; blastX = (int)lx; blastY = (int)ly;
                    int idx = g.sharedPool ? 0 : 0;   // single 0x0400 mask -> pool 0 (see header note)
                    g.mHealth[idx] -= g.mDmg[idx];
                    if (g.mHealth[idx] < 0) g.mHealth[idx] = 0;
                    SDL_Log("  monster hit: hp[%d]=%d (dmg %d, thresh %d)", idx, g.mHealth[idx],
                            g.mDmg[idx], g.mThresh[idx]);
                    if (g.mThresh[idx] != 0xff && g.mHealth[idx] <= g.mThresh[idx]) {
                        g.monsterKilled = idx;
                        SDL_Log("  MONSTER KILLED (target %d) -> cutting clip", idx);
                        return ClipEnd::MonsterKilled;
                    }
                }
            } else if (mask) {
                // Nav click: queue it (frame > 5 grace, measured); consumed at beat end.
                uint32_t z = Level::classifyZone((int)lx, (int)ly, mask);
                if (z && frame > 5) {
                    g.queuedZone = z;
                    SDL_Log("  nav click queued: zone 0x%03x", z);
                }
            }
        }

        // Zones telegraph (cursor settles/points) only in the clip's LAST 25 frames,
        // or any time a monster is aimable - measured (qte_frame_input vs be484).
        bool zonesShown = g.aimActive || frame >= c.fmv->totalFrames() - 25;
        uint32_t over = (mask && zonesShown) ? Level::classifyZone((int)lx, (int)ly, mask) : 0;
        stepCursor(g, over);
        if (blastFrame >= 1 && blastFrame <= 4) blastFrame++;
        present(c, rgba, mask, lx, ly, shield, dmgFrame,
                blastFrame >= 2 && blastFrame <= 5 ? blastFrame - 1 : 0, blastX, blastY);
        pace(next, frame_ms);
    }
    return ClipEnd::Eof;
}

// Idle overlay frame for a WAIT beat (nothing selected): hold the framebuffer,
// keep HUD/cursor live, and let a nav click queue. One call = one frame.
bool idleFrame(Ctx& c, uint32_t mask, std::vector<uint8_t>& rgba) {
    const double frame_ms = 1000.0 / c.fps;
    static Uint64 next = 0;
    if (next == 0) next = SDL_GetTicks();
    GameState& g = *c.g;
    float lx = 160, ly = 100; bool shieldHeld = false, quit = false;
    bool fired = pollInput(c, lx, ly, shieldHeld, quit);
    if (quit) return false;
    if (g.endgameArmed && g.endgameCountdown > 0) g.endgameCountdown--;
    if (fired && mask) {
        uint32_t z = Level::classifyZone((int)lx, (int)ly, mask);
        if (z) { g.queuedZone = z; SDL_Log("  nav click queued (idle): zone 0x%03x", z); }
    }
    stepCursor(g, mask ? Level::classifyZone((int)lx, (int)ly, mask) : 0);
    present(c, rgba, mask, lx, ly, shieldHeld && g.ammo > 0, false, 0, 0, 0);
    pace(next, frame_ms);
    return true;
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
    assets.haveBlast = true;
    for (int i = 0; i < 4; i++) {
        char nm[32]; std::snprintf(nm, sizeof nm, "/SPR/BLAST%d.SPR", i + 1);
        assets.haveBlast &= assets.blast[i].load(base + nm);
    }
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
    spec.freq = fmv.sampleRate();   // from the VOC time constant (22222 Hz in practice)
    SDL_AudioStream* audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) SDL_ResumeAudioStreamDevice(audio);

    std::srand(1);   // match the game's default rand() seed for reproducibility

    GameState g;
    g.flags.assign(0x10000, 0);
    g.playCount.assign(0x300, 0);
    // Level number drives the 0x0003 terminator semantics (countdown on level 2).
    for (char ch : b32Path) if (ch >= '1' && ch <= '9') g.levelNum = ch - '0';
    Ctx c{ren, tex, audio, &fmv, &assets, &lvl, fmv.fps(), &g};

    uint32_t cur = startNode;
    int32_t returnNode = (int32_t)startNode;   // qte_return_node
    bool quit = false;
    int guard = 0;
    std::vector<uint8_t> idleRgba(Fmv::WIDTH * Fmv::HEIGHT * 4);

    while (!quit && g.outcome == 0 && lvl.valid(cur) && guard++ < 20000) {
        if (g.beatTimer > 0) g.beatTimer--;

        // ---- SCAN: walk the node's entries, select at most one (measured VM). ----
        int selected = -1;
        int bestPlayCount = 0xff;
        uint32_t entryCount = 0;
        for (uint32_t o = cur; lvl.valid(o); o += 8, entryCount++) {
            Level::Entry e = lvl.at(o);
            if (e.op == 0x0000) break;
            switch (e.op) {
                case 0x0001:
                case 0x0100:
                    selected = (int)entryCount;
                    break;
                case 0x0101: case 0x0102: case 0x0104: case 0x0108:
                case 0x0110: case 0x0120: case 0x0140:
                    if (g.queuedZone == (0x100u | (e.op & 0xffu))) {
                        g.queuedZone = 0x100;   // consume
                        selected = (int)entryCount;
                    }
                    break;
                case 0x0300: {
                    int cnt = g.playCount[e.param % g.playCount.size()] & 0xff;
                    if (cnt < bestPlayCount) { bestPlayCount = cnt; selected = (int)entryCount; }
                    break;
                }
                case 0x0301:
                    if (g.health == 0) selected = (int)entryCount;
                    break;
                case 0x0303:
                    if (g.health == 0) { g.queuedZone = 0x100; selected = (int)entryCount; }
                    break;
                case 0x0304:
                    g.queuedZone = 0x100;
                    selected = (int)entryCount;
                    break;
                case 0x0302: case 0x0314:
                    if (g.monsterKilled != -1) selected = (int)entryCount;
                    break;
                case 0x0310: case 0x0311: case 0x0312: case 0x0313:
                    if (g.monsterKilled == (int)(e.op - 0x0310)) selected = (int)entryCount;
                    break;
                case 0x0305:
                    selected = (int)entryCount;   // acts as skip-through (see ACT)
                    break;
                case 0x0605:
                    if (g.beatTimer == 0) selected = (int)entryCount;
                    break;
                // ---- side effects (no selection) ----
                case 0x0003:
                    if (g.levelNum == 2 && !g.endgameArmed) {
                        g.endgameArmed = true; g.endgameCountdown = 9999;
                        SDL_Log("beat@0x%04x: 0x0003 -> endgame countdown ARMED", cur);
                    } else {
                        g.outcome = -1;
                        SDL_Log("beat@0x%04x: 0x0003 -> LEVEL COMPLETE", cur);
                    }
                    break;
                case 0x0004:
                    SDL_Log("beat@0x%04x: play VOC #%d (audio TODO)", cur, e.param);
                    break;
                case 0x0200:
                    for (int b = 0; b < 4; b++) g.mHealth[b] = ((uint32_t)e.operand >> (b * 8)) & 0xff;
                    g.aimActive = true;
                    g.sharedPool = (e.param == 0);
                    SDL_Log("beat@0x%04x: monster health {%d,%d,%d,%d} pool=%s", cur,
                            g.mHealth[0], g.mHealth[1], g.mHealth[2], g.mHealth[3],
                            g.sharedPool ? "shared" : "per-target");
                    break;
                case 0x0201:
                    for (int b = 0; b < 4; b++) g.mDmg[b] = ((uint32_t)e.operand >> (b * 8)) & 0xff;
                    break;
                case 0x0202:
                    for (int b = 0; b < 4; b++) g.mThresh[b] = ((uint32_t)e.operand >> (b * 8)) & 0xff;
                    break;
                case 0x0203:
                    g.aimActive = false;
                    for (int b = 0; b < 4; b++) g.mThresh[b] = 0xff;
                    break;
                case 0x0204:
                    for (int b = 0; b < 4; b++) g.mHealth[b] += ((uint32_t)e.operand >> (b * 8)) & 0xff;
                    break;
                case 0x0205:
                    for (int b = 0; b < 4; b++) g.mHealth[b] &= ((uint32_t)e.operand >> (b * 8)) & 0xff;
                    break;
                case 0x0600:
                    if (g.flags[e.param] != 0) { o += 8; entryCount++; }
                    break;
                case 0x0601:
                    if (g.flags[e.param] == 0) { o += 8; entryCount++; }
                    break;
                case 0x0602:
                    g.flags[e.param] = (uint16_t)((uint32_t)e.operand & 0xffff);
                    break;
                case 0x0604:
                    g.beatTimer = e.param;
                    break;
                case 0x0606:
                    if (e.param == 0) {
                        g.ammoMax = g.ammoMax * 3 / 2;
                        SDL_Log("beat@0x%04x: PICKUP ammo cap -> %d", cur, g.ammoMax);
                    } else {
                        g.health = g.maxHealth;
                        SDL_Log("beat@0x%04x: PICKUP full heal", cur);
                    }
                    break;
                case 0x0607:
                case 0x0608: {
                    uint32_t o2 = o + 8;
                    if (lvl.valid(o2) && g.hooks.size() < 512) {
                        Level::Entry e2 = lvl.at(o2);
                        g.hooks.push_back({e.op == 0x0608 ? 1 : 0, (int)e.param,
                                           (int)e2.param, 0, e2.operand, e.operand});
                    }
                    o += 8; entryCount++;   // consumes the second entry
                    break;
                }
                default:
                    break;   // unknown op = no-op (measured: scan-table miss)
            }
        }

        // ---- No selection = WAIT beat: idle frames until a click queues. ----
        if (selected < 0) {
            uint32_t mask = lvl.activeZones(cur);
            if (!mask && g.queuedZone == 0) {
                // Nothing selectable and nothing clickable: dead node.
                SDL_Log("beat@0x%04x: WAIT with empty mask -> walk ends (hp=%d)", cur, g.health);
                break;
            }
            if (!idleFrame(c, mask, idleRgba)) break;   // quit
            continue;   // re-scan (queued click may now select a zone entry)
        }

        // ---- ACT on the selected entry. ----
        Level::Entry sel = lvl.at(cur + (uint32_t)selected * 8);
        bool interactive = !(sel.op == 0x0001 || sel.op == 0x0304);
        int playSeg = -1;
        switch (sel.op) {
            case 0x0300:
                g.playCount[sel.param % g.playCount.size()]++;
                playSeg = sel.param;
                break;
            case 0x0302: case 0x0314:
                g.aimActive = false;
                for (int b = 0; b < 4; b++) g.mThresh[b] = 0xff;
                playSeg = sel.param;
                break;
            case 0x0310:
                g.mThresh[0] = 0xff;
                playSeg = sel.param;
                break;
            case 0x0304:
                g.outcome = 1;
                playSeg = sel.param;
                SDL_Log("beat@0x%04x: 0x0304 terminal -> outcome FAIL (clip still plays)", cur);
                break;
            case 0x0305:
                SDL_Log("beat@0x%04x: 0x0305 shoot stage %d SKIPPED (by design) -> chain operand",
                        cur, sel.param - 500);
                playSeg = -1;
                break;
            default:
                playSeg = sel.param;
                break;
        }
        if (playSeg == 0xffff || (playSeg >= 0 && lvl.segOffset(playSeg) == 0xffffffffu))
            playSeg = -1;

        // ---- Ambush substitution (0x0607/0x0608 hooks; the reaction window's real job). ----
        bool branched = false;
        g.reactionWindow += 4;
        if (playSeg >= 0 && (std::rand() & 0xff) < g.reactionWindow) {
            int pick = -1, bestUse = 0x7fffffff;
            for (size_t i = 0; i < g.hooks.size(); i++)
                if (g.hooks[i].trigSeg == playSeg && g.hooks[i].useCount < bestUse) {
                    bestUse = g.hooks[i].useCount; pick = (int)i;
                }
            if (pick >= 0) {
                GameState::Hook& h = g.hooks[pick];
                h.useCount++;
                if ((uint32_t)h.jump != 0xffffu) {
                    returnNode = (h.kind == 0) ? h.retOperand : (int32_t)cur;
                    cur = (uint32_t)h.jump;
                    playSeg = h.substSeg;
                    g.reactionWindow = 0;
                    branched = true;
                    SDL_Log("  AMBUSH: substitute seg %d, jump 0x%04x (return 0x%04x)",
                            playSeg, cur, (uint32_t)returnNode);
                }
            }
        }
        if (!branched) {
            uint32_t nxt = (uint32_t)sel.operand;
            cur = (nxt == 0xffffu) ? (uint32_t)returnNode : nxt;
        }

        SDL_Log("beat: sel op=0x%04x seg=%d -> node 0x%04x (hp=%d ammo=%d kill=%d win=%d)",
                sel.op, playSeg, cur, g.health, g.ammo, g.monsterKilled, g.reactionWindow);

        // ---- Play the selected/substituted segment. ----
        if (playSeg >= 0) {
            uint32_t mask = lvl.activeZones(cur);   // zones of the DESTINATION beat accept clicks
            uint32_t off = lvl.segOffset(playSeg);
            g.monsterKilled = -1;                   // cleared per segment (qte_play_node)
            if (off != 0xffffffffu && fmv.seekSegment(off)) {
                c.fps = fmv.fps();
                ClipEnd ce = playClip(c, mask, interactive);
                if (ce == ClipEnd::Quit) quit = true;
                // MonsterKilled: clip already cut; monsterKilled stays latched for the
                // next scan (0x031x death entries). Eof/Skipped: nothing extra.
            }
        }

        if (g.endgameArmed && g.endgameCountdown == 0) {
            g.outcome = 2;
            SDL_Log("endgame countdown EXPIRED -> outcome 2 (OUTATIME)");
        }
    }

    SDL_Log("walk ended: outcome=%d beats=%d hp=%d ammo=%d", g.outcome, guard, g.health, g.ammo);
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    // Outcome mapping (game_main_sequence): -1 complete, 1 fail, 2 out-of-time.
    return g.outcome == -1 ? 0 : (int)g.outcome;
}
