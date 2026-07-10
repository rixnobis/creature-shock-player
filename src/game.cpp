#include "game.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "app.h"
#include "fmv.h"
#include "level.h"
#include "sprite.h"

// QTE walker + game shell, faithful port of the MEASURED run_level_qte VM
// (SHOCK.LE Ghidra v8: scan jumptable @0x12bf9 recovered + block write-perms
// fixed).
//
// Beat = SCAN all entries of the node selecting AT MOST ONE (unconditional
// 0x0001/0x0100, click-zone 0x01xx, least-played 0x0300 variety pick, if-dead
// 0x0301/0x0303, terminal 0x0304, monster-killed 0x0302/0x0310..0x0314, timer
// 0x0605), then ACT (play seg=param, chain node=operand, 0xffff = return node),
// with a rand-gated AMBUSH substitution (0x0607/0x0608 hooks) first.
// Side effects during scan: 0x0003 level terminator (+ level-2 countdown),
// 0x0004 VOC, 0x0200-0x0205 monster health/dmg/threshold regs, 0x0600-0x0602
// flags VM, 0x0604 timer, 0x0606 pickup, 0x0305 shoot stage (SKIPPED by design:
// chain through its operand).
//
// HUD (draw_hud@0x11b05 + FUN_000118e2 digits + FUN_00010cbe compass):
// right panel PANEL/PANEL_A at (0x13f,0x93); bombs column x=0x107; compass
// DIR0-F at (0xdc,0xac) interpolating node facing nibbles across the clip;
// one multiplexed status window (modes: 0 threat radar, 1 gun, 2 player
// status, 3 countdown; events switch it, it auto-reverts); during fights
// monster/player/ammo % digits (NUM0-9 + NUMA '%').
// Cursor = ARROW2.ANL (46 frames; load_arrow_anim@beff8): ring 0-15 spins idle
// / settles to compass frame over a zone, +20 = blink set, 40/41 = miss/hit
// fire cursor when a monster is aimable.
// Bomb (be614/be604/be634): 3 per level; trigger opens a 6-frame window of
// free hit resolution (damages the monster without aiming). Bound to middle
// click (from memory of the game; the original event code is not yet mapped).
//
// Known deliberate gaps (logged where they trigger): 0x0311-0x0313 multi-target
// kills hit-test only the single 0x0400 mask (idx 0); intermission .LBM stat
// screens and the credits roll are logged, not rendered; 0x0004 VOCs / all SFX
// and MIDI music are not played yet.

namespace {

bool fileExists(const std::string& p) {
    FILE* f = std::fopen(p.c_str(), "rb");
    if (f) {
        std::fclose(f);
        return true;
    }
    return false;
}

struct Assets {
    Palette pal;
    Sprite shield, panel, panelA, bombSpr;
    Sprite blast[4];               // BLAST1-4.SPR shot impact animation
    Sprite dir[16];                // DIR0-F: HUD compass rose frames
    Sprite num[11];                // NUM0-9 digits + NUMA ('%')
    Sprite dpMonA[6];              // DP_MON0-5: threat radar animation
    Sprite dpPlyA[7];              // DP_PLY0-6: player status faces
    Sprite dsMon[4];               // DS_MON0-3: fight monster icon animation
    Sprite dsMan[2], dsGun[2];     // fight player/ammo icons (blink pairs)
    Sprite dpGun, dpMonS, dpPlyS;  // single status icons
    std::vector<Sprite> arrow;     // ARROW2.ANL: the mouse cursor (46 frames)
    bool havePanel = false, haveShield = false, haveBomb = false, haveBlast = false, haveDir = false, haveNum = false,
         haveArrow = false, haveStatus = false;

    bool load(const std::string& base) {
        pal.load(base + "/PAL/DEFAULT.PAL");
        havePanel = panel.load(base + "/SPR/PANEL.SPR") & panelA.load(base + "/SPR/PANEL_A.SPR");
        haveShield = shield.load(base + "/SPR/SHIELD.SPR");
        haveBomb = bombSpr.load(base + "/SPR/BOMB.SPR");
        haveBlast = true;
        for (int i = 0; i < 4; i++) {
            char nm[48];
            std::snprintf(nm, sizeof nm, "%s/SPR/BLAST%d.SPR", base.c_str(), i + 1);
            haveBlast &= blast[i].load(nm);
        }
        haveDir = true;
        for (int i = 0; i < 16; i++) {
            char nm[48];
            std::snprintf(nm, sizeof nm, "%s/SPR/DIR%X.SPR", base.c_str(), i);
            haveDir &= dir[i].load(nm);
        }
        haveNum = true;
        for (int i = 0; i < 10; i++) {
            char nm[48];
            std::snprintf(nm, sizeof nm, "%s/SPR/NUM%d.SPR", base.c_str(), i);
            haveNum &= num[i].load(nm);
        }
        haveNum &= num[10].load(base + "/SPR/NUMA.SPR");
        haveStatus = true;
        for (int i = 0; i < 6; i++) {
            char nm[48];
            std::snprintf(nm, sizeof nm, "%s/SPR/DP_MON%d.SPR", base.c_str(), i);
            haveStatus &= dpMonA[i].load(nm);
        }
        for (int i = 0; i < 7; i++) {
            char nm[48];
            std::snprintf(nm, sizeof nm, "%s/SPR/DP_PLY%d.SPR", base.c_str(), i);
            haveStatus &= dpPlyA[i].load(nm);
        }
        for (int i = 0; i < 4; i++) {
            char nm[48];
            std::snprintf(nm, sizeof nm, "%s/SPR/DS_MON%d.SPR", base.c_str(), i);
            haveStatus &= dsMon[i].load(nm);
        }
        haveStatus &= dsMan[0].load(base + "/SPR/DS_MAN0.SPR") & dsMan[1].load(base + "/SPR/DS_MAN1.SPR");
        haveStatus &= dsGun[0].load(base + "/SPR/DS_GUN0.SPR") & dsGun[1].load(base + "/SPR/DS_GUN1.SPR");
        haveStatus &= dpGun.load(base + "/SPR/DP_GUN.SPR");
        haveStatus &= dpMonS.load(base + "/SPR/DP_MON.SPR");
        haveStatus &= dpPlyS.load(base + "/SPR/DP_PLY.SPR");
        haveArrow = loadAnl(base + "/BRIEF/ARROW2.ANL", arrow, 46) && arrow.size() == 46;
        if (!haveArrow) SDL_Log("assets: ARROW2.ANL missing/undecodable - falling back to line crosshair");
        return true;
    }
};

// Measured zone -> cursor/compass frame (qte_frame_input@0x111db). 0x120/0x140
// use the two-step pairs 16/17 and 18/19 (arrow frames beyond the ring).
int zoneCursorFrame(uint32_t zone) {
    switch (zone) {
        case 0x101:
            return 0;
        case 0x110:
            return 2;
        case 0x104:
            return 4;
        case 0x102:
            return 12;
        case 0x108:
            return 14;
        case 0x120:
            return 16;
        case 0x140:
            return 18;
    }
    return -1;
}

struct GameState {
    int health = 70, maxHealth = 70;
    int ammo = 32, ammoMax = 32;
    int bombs = 3;       // be614
    int bombWindow = 0;  // be604: frames of free hit resolution left
    // Monster combat registers (0x0200/0x0201/0x0202; bdf6c/bdf5c/bdf4c).
    int mHealth[4] = {0, 0, 0, 0};
    int mDmg[4] = {0, 0, 0, 0};
    int mThresh[4] = {0xff, 0xff, 0xff, 0xff};
    bool aimActive = false;  // be624
    bool sharedPool = true;  // be440 == 0
    int monsterKilled = -1;  // be480
    // Graph state.
    std::vector<uint16_t> flags;      // level_flags @0xbcefc
    std::vector<uint16_t> playCount;  // level_hit_counts @0xbc8fc (0x0300 variety)
    struct Hook {
        int kind, trigSeg, substSeg, useCount;
        int32_t jump, retOperand;
    };
    std::vector<Hook> hooks;    // 0x0607/0x0608 ambush hooks
    int reactionWindow = 0xa0;  // gates AMBUSHES, not player hits
    int beatTimer = 0;          // 0x0604/0x0605
    // Level termination.
    int levelNum = 1;
    bool endgameArmed = false;  // be418
    int endgameCountdown = 0;   // be41c
    int outcome = 0;            // 0 running, -1 complete, 1 fail, 2 out-of-time
    // Nav click queue + cursor.
    uint32_t queuedZone = 0;  // 0x100|bit, 0 = none
    int cursorFrame = 0;      // 7225a
    // Debug telemetry (live VM position, surfaced in the Debug window).
    int curNode = -1;  // node offset currently being scanned/played
    int curClip = -1;  // clip/segment id currently playing (-1 = none)
    // HUD state (draw_hud).
    int hudMode = 0;                 // be4a8: 0 radar, 1 gun, 2 player, 3 countdown
    int hudTick = 0;                 // be4ac
    int facing = 0, facingPrev = 0;  // be46c / be470 (sentinel param & 0xf)
    int threat = 0, threatPrev = 0;  // be438 / be430 (sentinel param & 0xf0)
    int turnDir = 0;                 // be424

    void setHud(int mode) {
        hudMode = mode;
        hudTick = 0;
    }  // FUN_00010f54
    void resetLevel(int lev, int difficultyHealth) {
        health = maxHealth = difficultyHealth;
        ammo = ammoMax = 32;
        bombs = 3;
        bombWindow = 0;
        for (int i = 0; i < 4; i++) {
            mHealth[i] = 0;
            mDmg[i] = 0;
            mThresh[i] = 0xff;
        }
        aimActive = false;
        sharedPool = true;
        monsterKilled = -1;
        flags.assign(0x10000, 0);
        playCount.assign(0x300, 0);
        hooks.clear();
        reactionWindow = 0xa0;
        beatTimer = 0;
        levelNum = lev;
        endgameArmed = false;
        endgameCountdown = 0;
        outcome = 0;
        queuedZone = 0;
        cursorFrame = 0;
        curNode = curClip = -1;
        hudMode = 0;
        hudTick = 0;
        facing = facingPrev = threat = threatPrev = turnDir = 0;
    }
};

// 4-digit numeric display (FUN_000118e2): NUM sprites at x,+7,+14,+21 with
// leading-zero suppression; optional trailing '%' (NUMA). slot -> position.
void drawNumber(uint8_t* rgba, const Assets& a, int value, int max, int slot) {
    if (!a.haveNum || max == 0) return;
    static const struct {
        int x, y;
        bool pct;
    } SLOT[5] = {
        {0x110, 0xb3, false}, {0x108, 0xb3, true}, {0x10f, 0x9d, false}, {0x10f, 0xa8, false}, {0x10f, 0xb3, false}};
    if (slot < 0 || slot > 4) return;
    int v = value < 0 ? 0 : value;
    int shown = (slot == 0) ? v : (v * 100) / max;  // slot 0 = raw, others = percent-style
    int x = SLOT[slot].x, y = SLOT[slot].y;
    int th = shown / 1000, hu = (shown % 1000) / 100, te = (shown % 100) / 10, un = shown % 10;
    if (th) a.num[th].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, x, y, a.pal);
    if (th || hu) a.num[hu].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, x + 7, y, a.pal);
    if (th || hu || te) a.num[te].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, x + 14, y, a.pal);
    a.num[un].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, x + 21, y, a.pal);
    if (SLOT[slot].pct) a.num[10].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, x + 28, y, a.pal);
}

// Compass frame interpolation (FUN_00010cbe): rotate from facingPrev toward
// facing across the clip, in turnDir (1 = up through the ring, 2 = down).
int compassFrame(const GameState& g, int frame, int total) {
    if (total <= 0) return g.facing & 0xf;
    int cur = g.facing, prev = g.facingPrev, f = cur;
    if (g.turnDir == 1) {
        int hi = (cur < prev) ? cur + 0x10 : cur;
        f = prev + (frame * (hi - prev + 1)) / total;
    } else if (g.turnDir == 2) {
        int lo = (prev < cur) ? prev + 0x10 : prev;  // rotate downward
        f = prev - (frame * (lo - cur + 1)) / total;
    }
    return f & 0xf;
}

// Full HUD per draw_hud@0x11b05. Drawn only on interactive beats.
void drawHud(uint8_t* rgba, const Assets& a, GameState& g, int frame, int total) {
    if (a.havePanel) {
        a.panel.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x13f, 0x93, a.pal);
        a.panelA.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x13f, 0x93, a.pal);
    }
    if (a.haveBomb) {
        if (g.bombs > 2) a.bombSpr.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x107, 0x9c, a.pal);
        if (g.bombs > 1) a.bombSpr.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x107, 0xaa, a.pal);
        if (g.bombs > 0) a.bombSpr.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x107, 0xb8, a.pal);
    }
    if (a.haveDir) a.dir[compassFrame(g, frame, total)].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0xdc, 0xac, a.pal);
    g.hudTick++;
    if (g.aimActive) {
        // Fight readout: monster icon anim + blink warnings + three percentages.
        if (a.haveStatus) {
            a.dsMon[(g.hudTick / 2) & 3].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x110, 0x9c, a.pal);
            bool blink = (g.hudTick & 4) != 0;
            a.dsMan[(blink && g.health < g.maxHealth / 4) ? 1 : 0].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x110, 0xa8,
                                                                        a.pal);
            a.dsGun[(blink && g.ammo < g.ammoMax / 4) ? 1 : 0].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x110, 0xb6, a.pal);
        }
        int mSum = g.mHealth[0] + g.mHealth[1] + g.mHealth[2] + g.mHealth[3];
        drawNumber(rgba, a, mSum, 0xff, 2);
        drawNumber(rgba, a, g.health, g.maxHealth, 3);
        drawNumber(rgba, a, g.ammo, g.ammoMax, 4);
        return;
    }
    switch (g.hudMode) {
        case 0: {  // threat radar: value ramps prev->cur threat across the clip + jitter
            int ramp = total > 0 ? g.threatPrev + ((g.threat - g.threatPrev) * frame) / total : g.threat;
            int val = ramp + (std::rand() & 7) - 4;
            if (val < 0) val = 0;
            if (a.haveStatus) {
                a.dpMonA[(g.hudTick / 2) % 6].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x110, 0x9d, a.pal);
                a.dpMonS.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x11c, 0x9d, a.pal);
            }
            drawNumber(rgba, a, val, 0xff, 1);
            if (g.hudTick == 0x5a) g.setHud(2);  // radar auto-cycles to player status
            break;
        }
        case 1:  // gun / out-of-ammo attention
            if (a.haveStatus) a.dpGun.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x10e, 0x9e, a.pal);
            drawNumber(rgba, a, g.ammo, g.ammoMax, 1);
            if (g.hudTick == 0x1e) g.setHud(0);
            break;
        case 2: {  // player status face (blinks by missing health)
            if (a.haveStatus) {
                int idx = ((g.hudTick & 4) == 0) ? 0 : (100 - (g.health * 100) / (g.maxHealth ? g.maxHealth : 1)) / 15;
                if (idx < 0) idx = 0;
                if (idx > 6) idx = 6;
                a.dpPlyA[idx].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x110, 0x9d, a.pal);
                a.dpPlyS.blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x11c, 0x9d, a.pal);
            }
            drawNumber(rgba, a, g.health, g.maxHealth, 1);
            if (g.hudTick == 0x1e) g.setHud(g.endgameArmed ? 3 : 0);
            break;
        }
        case 3:  // endgame countdown: DIR-ring spinner + raw number
            if (a.haveDir)
                a.dir[(g.endgameCountdown >> 2) & 0xf].blit(rgba, Fmv::WIDTH, Fmv::HEIGHT, 0x11c, 0xa7, a.pal);
            drawNumber(rgba, a, g.endgameCountdown, 1, 0);
            if (g.hudTick == 0x1e) g.setHud(0);
            break;
    }
}

struct Ctx {
    App* app = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* tex = nullptr;
    SDL_AudioStream* audio = nullptr;
    Fmv* fmv = nullptr;
    const Assets* assets = nullptr;
    const Level* lvl = nullptr;
    int fps = 15;
    GameState* g = nullptr;
    bool debugOverlays = true;
};

bool targetHit(const Fmv::Target& t, int px, int py) {
    if (!t.valid || t.mask.empty()) return false;
    int lx = px - t.x, ly = py - t.y;
    if (lx < 0 || ly < 0 || lx >= t.w || ly >= t.h) return false;
    int bpr = t.w / 8;
    int idx = ly * bpr + (lx >> 3);
    if (idx < 0 || idx >= (int)t.mask.size()) return false;
    return (t.mask[idx] & (0x80 >> (lx & 7))) != 0;
}

// Step the cursor ring one frame toward its target (shortest way, &0xf), or
// spin when idle - measured (qte_frame_input, 7225a/7225e).
void stepCursor(GameState& g, uint32_t zoneUnderCursor) {
    int want = zoneUnderCursor ? zoneCursorFrame(zoneUnderCursor) : -1;
    if (want < 0) {
        g.cursorFrame = (g.cursorFrame + 1) & 0xf;
        return;
    }
    if (want >= 16) {
        g.cursorFrame = want;
        return;
    }  // up/down two-step frames
    if (g.cursorFrame >= 16) g.cursorFrame &= 0xf;
    if (g.cursorFrame == want) return;
    int fwd = (want - g.cursorFrame) & 0xf, back = (g.cursorFrame - want) & 0xf;
    g.cursorFrame = (back < fwd) ? ((g.cursorFrame - 1) & 0xf) : ((g.cursorFrame + 1) & 0xf);
}

// Live game internals, surfaced in an ImGui window toggled from the System menu.
void drawDebugWindow(Ctx& c, int frame, int total) {
    GameState& g = *c.g;
    Fmv& fmv = *c.fmv;
    if (!ImGui::Begin("Debug", &c.app->showDebug())) {
        ImGui::End();
        return;
    }

    if (ImGui::CollapsingHeader("FMV", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("frame  %d / %d", frame, total);
        ImGui::Text("fps %d   rate %d Hz", fmv.fps(), fmv.sampleRate());
        ImGui::Text("eof %s   0x0401 %d", fmv.eof() ? "yes" : "no", fmv.marker0401());
        const Fmv::Target& t = fmv.target();
        if (t.valid)
            ImGui::Text("target @(%d,%d) %dx%d", t.x, t.y, t.w, t.h);
        else
            ImGui::TextDisabled("no 0x0400 target");
    }
    if (ImGui::CollapsingHeader("Player", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("health %d / %d", g.health, g.maxHealth);
        ImGui::Text("ammo   %d / %d", g.ammo, g.ammoMax);
        ImGui::Text("bombs  %d   window %d", g.bombs, g.bombWindow);
    }
    if (ImGui::CollapsingHeader("Combat", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("aim %s   pool %s   killed %d", g.aimActive ? "live" : "off",
                    g.sharedPool ? "shared" : "split", g.monsterKilled);
        if (ImGui::BeginTable("mon", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableSetupColumn("#");
            ImGui::TableSetupColumn("hp");
            ImGui::TableSetupColumn("dmg");
            ImGui::TableSetupColumn("thr");
            ImGui::TableHeadersRow();
            for (int i = 0; i < 4; i++) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%d", i);
                ImGui::TableNextColumn();
                ImGui::Text("%d", g.mHealth[i]);
                ImGui::TableNextColumn();
                ImGui::Text("%d", g.mDmg[i]);
                ImGui::TableNextColumn();
                if (g.mThresh[i] == 0xff)
                    ImGui::TextDisabled("-");
                else
                    ImGui::Text("%d", g.mThresh[i]);
            }
            ImGui::EndTable();
        }
    }
    if (ImGui::CollapsingHeader("Graph / VM", ImGuiTreeNodeFlags_DefaultOpen)) {
        char nodeBuf[16];
        if (g.curNode >= 0)
            std::snprintf(nodeBuf, sizeof nodeBuf, "0x%04x", (unsigned)g.curNode);
        else
            std::snprintf(nodeBuf, sizeof nodeBuf, "-");
        ImGui::Text("level %d   node %s   clip %d", g.levelNum, nodeBuf, g.curClip);
        ImGui::Text("outcome %d   beatTimer %d   reactWin 0x%02x", g.outcome, g.beatTimer, g.reactionWindow);
        ImGui::Text("queuedZone 0x%03x   cursor %d", g.queuedZone, g.cursorFrame);
        ImGui::Text("facing %d   threat 0x%02x   turn %d", g.facing, g.threat, g.turnDir);
        ImGui::Text("hud mode %d   tick %d", g.hudMode, g.hudTick);
        if (g.endgameArmed) ImGui::Text("ENDGAME countdown %d", g.endgameCountdown);
    }
    ImGui::Separator();
    ImGui::Checkbox("Zone / target overlays", &c.debugOverlays);
    ImGui::End();
}

void present(Ctx& c, std::vector<uint8_t>& rgba, uint32_t mask, int frame, int total, float lx, float ly, bool shield,
             bool dmgFrame, bool interactive, int blastFrame, int blastX, int blastY, bool overTarget) {
    GameState& g = *c.g;
    if (c.app->showDebug()) drawDebugWindow(c, frame, total);
    c.fmv->toRGBA(rgba.data());
    if (dmgFrame) tintDamage(rgba.data());
    if (interactive) drawHud(rgba.data(), *c.assets, g, frame, total);
    if (c.debugOverlays) {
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
                            o[0] = (uint8_t)(o[0] / 2 + 128);
                            o[2] = (uint8_t)(o[2] / 2 + 128);
                            o[1] /= 2;
                        }
                    }
                }
        }
    }
    if (blastFrame >= 1 && blastFrame <= 4 && c.assets->haveBlast)
        c.assets->blast[blastFrame - 1].blit(rgba.data(), Fmv::WIDTH, Fmv::HEIGHT, blastX, blastY, c.assets->pal);
    // Cursor: shield sprite / hit-miss fire cursor / arrow ring (with blink set).
    if (shield && c.assets->haveShield) {
        c.assets->shield.blit(rgba.data(), Fmv::WIDTH, Fmv::HEIGHT, (int)lx, (int)ly, c.assets->pal);
    } else if (c.assets->haveArrow) {
        int idx;
        if (interactive && g.aimActive && overTarget)
            idx = 41;  // hit cursor
        else if (interactive && g.aimActive && mask == 0)
            idx = 40;  // miss/fire cursor
        else {
            idx = g.cursorFrame;
            if (idx < 16 && ((frame & 4) == 0) && g.queuedZone == 0) idx += 20;  // blink set
        }
        if (idx >= (int)c.assets->arrow.size()) idx = g.cursorFrame & 0xf;
        c.assets->arrow[idx].blit(rgba.data(), Fmv::WIDTH, Fmv::HEIGHT, (int)lx, (int)ly, c.assets->pal);
    }
    c.app->uploadFrame(c.ren, c.tex, rgba.data());
    if (!c.assets->haveArrow && !shield) {
        SDL_SetRenderDrawColor(c.ren, 0xff, 0xc0, 0x30, 0xff);
        SDL_RenderLine(c.ren, lx - 5, ly, lx + 5, ly);
        SDL_RenderLine(c.ren, lx, ly - 5, lx, ly + 5);
    }
    // No present here: App::loop's endFrame (or idleFrame's explicit endFrame)
    // overlays ImGui and presents the composed frame.
}

enum class ClipEnd { Eof, MonsterKilled, Skipped, Quit };

// Play one segment with the full per-frame model (qte_frame_pre_cb + qte_frame_input).
ClipEnd playClip(Ctx& c, uint32_t mask, bool interactive) {
    std::vector<uint8_t> rgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    const double frame_ms = 1000.0 / c.fps;
    Uint64 next = SDL_GetTicks();
    GameState& g = *c.g;
    int frame = 0, total = c.fmv->totalFrames();
    int blastFrame = 0, blastX = 0, blastY = 0;

    ClipEnd result = ClipEnd::Eof;
    c.app->loop([&](App& app) {
        const AppInput& in = app.input();
        if (!c.fmv->nextFrame()) {
            result = ClipEnd::Eof;
            return false;
        }
        frame++;
        pushFmvAudio(c.audio, *c.fmv);

        if (g.endgameArmed && g.endgameCountdown > 0) g.endgameCountdown--;

        bool shield = interactive && in.shieldHeld && g.ammo > 0;
        if (shield) g.ammo--;  // shield costs 1 ammo per frame held

        // Bomb (be614/be604): opens a 6-frame free-hit window, no aim needed.
        if (interactive && in.bomb && g.bombs > 0 && g.bombWindow == 0) {
            g.bombs--;
            g.bombWindow = 6;
            SDL_Log("  BOMB fired (%d left)", g.bombs);
        }
        if (g.bombWindow > 0) {
            g.bombWindow--;
            if (g.aimActive) {
                int idx = g.sharedPool ? 0 : 0;
                g.mHealth[idx] -= g.mDmg[idx];
                if (g.mHealth[idx] < 0) g.mHealth[idx] = 0;
                if (g.mThresh[idx] != 0xff && g.mHealth[idx] <= g.mThresh[idx]) {
                    g.monsterKilled = idx;
                    SDL_Log("  MONSTER KILLED by bomb -> cutting clip");
                    result = ClipEnd::MonsterKilled;
                    c.app->uploadFrame(c.ren, c.tex, rgba.data());
                    return false;
                }
            }
        }

        // 0x0401 incoming damage: shield absorbs; else health -= value, clamp 0.
        int marker = c.fmv->marker0401();
        bool dmgFrame = marker >= 0;
        if (dmgFrame && !shield) {
            g.health -= (marker > 0 ? marker : 1);
            if (g.health < 0) g.health = 0;
            g.setHud(2);  // damage flips the HUD to player status (flash 2)
        }

        bool overTarget = targetHit(c.fmv->target(), (int)in.x, (int)in.y);
        if (in.fired && !shield) {
            if (!interactive) {
                if (frame > 11) {
                    SDL_Log("  cutscene skipped @frame %d", frame);
                    result = ClipEnd::Skipped;
                    return false;
                }
            } else if (g.aimActive && overTarget) {
                if (g.ammo > 1) {
                    g.ammo -= 4;
                    if (g.ammo < 0) g.ammo = 0;
                    blastFrame = 1;
                    blastX = (int)in.x;
                    blastY = (int)in.y;
                    g.setHud(0);
                    int idx = g.sharedPool ? 0 : 0;  // single 0x0400 mask -> pool 0
                    g.mHealth[idx] -= g.mDmg[idx];
                    if (g.mHealth[idx] < 0) g.mHealth[idx] = 0;
                    SDL_Log("  monster hit: hp[%d]=%d (dmg %d, thresh %d)", idx, g.mHealth[idx], g.mDmg[idx],
                            g.mThresh[idx]);
                    if (g.mThresh[idx] != 0xff && g.mHealth[idx] <= g.mThresh[idx]) {
                        g.monsterKilled = idx;
                        SDL_Log("  MONSTER KILLED (target %d) -> cutting clip", idx);
                        result = ClipEnd::MonsterKilled;
                        c.app->uploadFrame(c.ren, c.tex, rgba.data());
                        return false;
                    }
                } else {
                    g.setHud(1);  // empty click -> gun/ammo attention
                }
            } else if (mask) {
                uint32_t z = Level::classifyZone((int)in.x, (int)in.y, mask);
                if (z && frame > 5) {
                    g.queuedZone = z;
                    SDL_Log("  nav click queued: zone 0x%03x", z);
                }
            }
        }

        // Zone telegraph only in the clip's last 25 frames (or with a live monster).
        bool zonesShown = g.aimActive || frame >= total - 25;
        uint32_t over = (mask && zonesShown) ? Level::classifyZone((int)in.x, (int)in.y, mask) : 0;
        stepCursor(g, over);
        if (blastFrame >= 1 && blastFrame <= 4) blastFrame++;
        present(c, rgba, zonesShown ? mask : 0, frame, total, in.x, in.y, shield, dmgFrame, interactive,
                blastFrame >= 2 && blastFrame <= 5 ? blastFrame - 1 : 0, blastX, blastY, overTarget);
        paceFrame(next, frame_ms);
        return true;
    });
    if (!c.app->running() && result == ClipEnd::Eof) return ClipEnd::Quit;
    return result;
}

// Idle overlay frame for a WAIT beat. One call = one frame.
bool idleFrame(Ctx& c, uint32_t mask, std::vector<uint8_t>& rgba, Uint64& next) {
    const double frame_ms = 1000.0 / c.fps;
    GameState& g = *c.g;
    c.app->beginFrame();
    if (!c.app->running()) return false;
    const AppInput& in = c.app->input();
    if (g.endgameArmed && g.endgameCountdown > 0) g.endgameCountdown--;
    if (in.fired && mask) {
        uint32_t z = Level::classifyZone((int)in.x, (int)in.y, mask);
        if (z) {
            g.queuedZone = z;
            SDL_Log("  nav click queued (idle): zone 0x%03x", z);
        }
    }
    stepCursor(g, mask ? Level::classifyZone((int)in.x, (int)in.y, mask) : 0);
    present(c, rgba, mask, 0, 0, in.x, in.y, in.shieldHeld && g.ammo > 0, false, true, 0, 0, 0,
            targetHit(c.fmv->target(), (int)in.x, (int)in.y));
    // idleFrame drives frames itself (manual beginFrame above, not App::loop),
    // so it owns the matching endFrame that overlays ImGui and presents.
    c.app->endFrame();
    paceFrame(next, frame_ms);
    return true;
}

// ---- the measured run_level_qte VM ----
// Returns outcome: -1 complete, 1 fail, 2 out-of-time, 0 = user quit.
int runLevelVm(Ctx& c, const Level& lvl, Fmv& fmv, uint32_t startNode) {
    GameState& g = *c.g;
    uint32_t cur = startNode;
    int32_t returnNode = (int32_t)startNode;
    bool quit = false;
    int guard = 0;
    std::vector<uint8_t> idleRgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    Uint64 idleNext = SDL_GetTicks();

    while (!quit && g.outcome == 0 && lvl.valid(cur) && guard++ < 20000) {
        g.curNode = (int)cur;
        if (g.beatTimer > 0) g.beatTimer--;

        // ---- SCAN ----
        int selected = -1;
        int bestPlayCount = 0xff;
        uint32_t entryCount = 0;
        for (uint32_t o = cur; lvl.valid(o); o += 8, entryCount++) {
            Level::Entry e = lvl.at(o);
            if (e.op == 0x0000) {
                // Sentinel: facing nibble + flag-gated threat nibble (be46c/be438).
                if (e.param != 0xffff) {
                    g.facing = e.param & 0xf;
                    if ((uint32_t)e.operand == 0xffffu ||
                        ((uint32_t)e.operand < g.flags.size() && g.flags[(uint32_t)e.operand] != 0))
                        g.threat = e.param & 0xf0;
                }
                break;
            }
            switch (e.op) {
                case 0x0001:
                case 0x0100:
                    selected = (int)entryCount;
                    break;
                case 0x0101:
                case 0x0102:
                case 0x0104:
                case 0x0108:
                case 0x0110:
                case 0x0120:
                case 0x0140:
                    if (g.queuedZone == (0x100u | (e.op & 0xffu))) {
                        g.queuedZone = 0x100;
                        selected = (int)entryCount;
                        switch (e.op) {  // turn direction (be424)
                            case 0x0102:
                            case 0x0108:
                                g.turnDir = 2;
                                break;
                            case 0x0104:
                            case 0x0110:
                                g.turnDir = 1;
                                break;
                            default:
                                g.turnDir = 0;
                                break;
                        }
                    }
                    break;
                case 0x0300: {
                    int cnt = g.playCount[e.param % g.playCount.size()] & 0xff;
                    if (cnt < bestPlayCount) {
                        bestPlayCount = cnt;
                        selected = (int)entryCount;
                    }
                    break;
                }
                case 0x0301:
                    if (g.health == 0) selected = (int)entryCount;
                    break;
                case 0x0303:
                    if (g.health == 0) {
                        g.queuedZone = 0x100;
                        selected = (int)entryCount;
                    }
                    break;
                case 0x0304:
                    g.queuedZone = 0x100;
                    selected = (int)entryCount;
                    break;
                case 0x0302:
                case 0x0314:
                    if (g.monsterKilled != -1) selected = (int)entryCount;
                    break;
                case 0x0310:
                case 0x0311:
                case 0x0312:
                case 0x0313:
                    if (g.monsterKilled == (int)(e.op - 0x0310)) selected = (int)entryCount;
                    break;
                case 0x0305:
                    selected = (int)entryCount;
                    break;
                case 0x0605:
                    if (g.beatTimer == 0) selected = (int)entryCount;
                    break;
                // ---- side effects ----
                case 0x0003:
                    if (g.levelNum == 2 && !g.endgameArmed) {
                        g.endgameArmed = true;
                        g.endgameCountdown = 9999;
                        g.setHud(3);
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
                    if (g.flags[e.param] != 0) {
                        o += 8;
                        entryCount++;
                    }
                    break;
                case 0x0601:
                    if (g.flags[e.param] == 0) {
                        o += 8;
                        entryCount++;
                    }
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
                        g.setHud(1);
                        SDL_Log("beat@0x%04x: PICKUP ammo cap -> %d", cur, g.ammoMax);
                    } else {
                        g.health = g.maxHealth;
                        g.setHud(2);
                        SDL_Log("beat@0x%04x: PICKUP full heal", cur);
                    }
                    break;
                case 0x0607:
                case 0x0608: {
                    uint32_t o2 = o + 8;
                    if (lvl.valid(o2) && g.hooks.size() < 512) {
                        Level::Entry e2 = lvl.at(o2);
                        g.hooks.push_back(
                            {e.op == 0x0608 ? 1 : 0, (int)e.param, (int)e2.param, 0, e2.operand, e.operand});
                    }
                    o += 8;
                    entryCount++;
                    break;
                }
                default:
                    break;  // unknown op = no-op (scan-table miss)
            }
        }

        // ---- WAIT beat ----
        if (selected < 0) {
            uint32_t mask = lvl.activeZones(cur);
            if (!mask && g.queuedZone == 0) {
                SDL_Log("beat@0x%04x: WAIT with empty mask -> walk ends (hp=%d)", cur, g.health);
                break;
            }
            if (!idleFrame(c, mask, idleRgba, idleNext)) {
                quit = true;
                break;
            }
            continue;
        }

        // ---- ACT ----
        Level::Entry sel = lvl.at(cur + (uint32_t)selected * 8);
        bool interactive = !(sel.op == 0x0001 || sel.op == 0x0304);
        int playSeg = -1;
        switch (sel.op) {
            case 0x0300:
                g.playCount[sel.param % g.playCount.size()]++;
                playSeg = sel.param;
                break;
            case 0x0302:
            case 0x0314:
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
                SDL_Log("beat@0x%04x: 0x0305 shoot stage %d SKIPPED (by design) -> chain operand", cur,
                        sel.param - 500);
                playSeg = -1;
                break;
            default:
                playSeg = sel.param;
                break;
        }
        if (playSeg == 0xffff || (playSeg >= 0 && lvl.segOffset(playSeg) == 0xffffffffu)) playSeg = -1;
        g.curClip = playSeg;

        // ---- ambush substitution ----
        bool branched = false;
        g.reactionWindow += 4;
        if (playSeg >= 0 && (std::rand() & 0xff) < g.reactionWindow) {
            int pick = -1, bestUse = 0x7fffffff;
            for (size_t i = 0; i < g.hooks.size(); i++)
                if (g.hooks[i].trigSeg == playSeg && g.hooks[i].useCount < bestUse) {
                    bestUse = g.hooks[i].useCount;
                    pick = (int)i;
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
                    SDL_Log("  AMBUSH: substitute seg %d, jump 0x%04x (return 0x%04x)", playSeg, cur,
                            (uint32_t)returnNode);
                }
            }
        }
        if (!branched) {
            uint32_t nxt = (uint32_t)sel.operand;
            cur = (nxt == 0xffffu) ? (uint32_t)returnNode : nxt;
        }

        SDL_Log("beat: sel op=0x%04x seg=%d -> node 0x%04x (hp=%d ammo=%d kill=%d win=%d)", sel.op, playSeg, cur,
                g.health, g.ammo, g.monsterKilled, g.reactionWindow);

        // ---- play ----
        if (playSeg >= 0) {
            uint32_t mask = lvl.activeZones(cur);
            uint32_t off = lvl.segOffset(playSeg);
            g.facingPrev = g.facing;  // compass interpolates prev -> cur across the clip
            g.threatPrev = g.threat;
            g.monsterKilled = -1;
            if (off != 0xffffffffu && fmv.seekSegment(off)) {
                c.fps = fmv.fps();
                ClipEnd ce = playClip(c, mask, interactive);
                if (ce == ClipEnd::Quit) quit = true;
            }
            g.turnDir = 0;
        }

        if (g.endgameArmed && g.endgameCountdown == 0) {
            g.outcome = 2;
            SDL_Log("endgame countdown EXPIRED -> outcome 2 (OUTATIME)");
        }
    }

    SDL_Log("level ended: outcome=%d beats=%d hp=%d ammo=%d", g.outcome, guard, g.health, g.ammo);
    return quit ? 0 : g.outcome;
}

// Play a standalone .AVS cutscene (click after frame 11 skips). False = quit.
bool playAvs(Ctx& c, Fmv& fmv, const std::string& path) {
    if (!fmv.open(path)) return true;  // missing file: fine, just continue
    SDL_Log("cutscene: %s (%d frames)", path.c_str(), fmv.totalFrames());
    c.fmv = &fmv;
    c.fps = fmv.fps();
    ClipEnd ce = playClip(c, 0, false);
    fmv.close();
    return ce != ClipEnd::Quit;
}

// Play INT<n>_<part>.AVS parts until one is missing (FUN_000103d3's loop).
bool playIntSequence(Ctx& c, Fmv& fmv, const std::string& base, int n) {
    for (int part = 0;; part++) {
        char nm[64];
        std::snprintf(nm, sizeof nm, "%s/INTRO/INT%d_%d.AVS", base.c_str(), n, part);
        if (!fileExists(nm)) return true;
        if (!playAvs(c, fmv, nm)) return false;
    }
}

// Ending composition (play_ending_sequence@0x1065f; fly-death randoms omitted).
bool playEnding(Ctx& c, Fmv& fmv, const std::string& base, int which) {
    auto p = [&](const char* n) { return playAvs(c, fmv, base + "/INTRO/" + n); };
    if (which == -4 && !p("OUTATIME.AVS")) return false;
    if (!p("LASTSHOT.AVS")) return false;
    if ((which == 5 || which == -4) && !p("3GL.AVS")) return false;
    return p("THEEND.AVS");
}

Ctx makeCtx(App& app, Assets& assets, GameState& g, Level* lvl = nullptr, Fmv* fmv = nullptr) {
    Ctx c;
    PlayerShell& sh = app.shell();
    c.app = &app;
    c.ren = sh.ren;
    c.tex = sh.tex;
    c.audio = sh.audio;
    c.fmv = fmv;
    c.assets = &assets;
    c.lvl = lvl;
    c.fps = fmv ? fmv->fps() : 15;
    c.g = &g;
    return c;
}

int runLevelOnce(Ctx& c, GameState& g, Level& lvl, Fmv& fmv, int levelNum, uint32_t startNode) {
    g.resetLevel(levelNum, 70);
    c.fmv = &fmv;
    c.lvl = &lvl;
    c.fps = fmv.fps();
    return runLevelVm(c, lvl, fmv, startNode);
}

}  // namespace

LevelPaths levelPaths(const std::string& gamedir, int level) {
    LevelPaths p;
    char buf[256];
    std::snprintf(buf, sizeof buf, "%s/LEVEL%d.DAT", gamedir.c_str(), level);
    p.dat = buf;
    std::snprintf(buf, sizeof buf, "%s/BIN/_LEV%d.B32", gamedir.c_str(), level);
    p.b32 = buf;
    std::snprintf(buf, sizeof buf, "%s/LEVEL%d.POS", gamedir.c_str(), level);
    p.pos = buf;
    return p;
}

int runInteractive(App& app, const std::string& gamedir, int level, uint32_t startNode) {
    LevelPaths pp = levelPaths(gamedir, level);
    Level lvl;
    if (!lvl.load(pp.b32, pp.pos)) {
        std::fprintf(stderr, "level %d load failed (%s / %s)\n", level, pp.b32.c_str(), pp.pos.c_str());
        return 1;
    }
    Fmv fmv;
    if (!fmv.open(pp.dat)) {
        std::fprintf(stderr, "cannot open .DAT %s\n", pp.dat.c_str());
        return 1;
    }

    Assets assets;
    assets.load(gamedir);
    std::srand(1);

    GameState g;
    Ctx c = makeCtx(app, assets, g, &lvl, &fmv);
    int outcome = runLevelOnce(c, g, lvl, fmv, level, startNode);
    SDL_Log("walk ended: outcome=%d", outcome);
    return outcome == -1 ? 0 : outcome;
}

// Full playthrough: intro cutscenes -> levels 1..3 with story interstitials,
// endings on fail (then retry the level), fly-through stages skipped entirely.
// Sequence numbers per game_main_sequence@0x109c6.
int runPlaythrough(App& app, const std::string& gameDir) {
    Assets assets;
    assets.load(gameDir);
    std::srand(1);

    GameState g;
    Ctx c = makeCtx(app, assets, g);

    Fmv avs;
    g.resetLevel(1, 70);  // sane state for cutscene overlays
    // Boot + pre-story (menu skipped; INT1 is the title-loop reel).
    if (!playIntSequence(c, avs, gameDir, 0)) return 0;

    // Stage table: {pre-fly story, pre-level story (2nd part for lev3), level, post-level story}
    static const struct {
        int preFly, pre1, pre2, level, post;
    } STAGE[3] = {{2, 3, -1, 1, 4}, {5, 6, -1, 2, 7}, {-1, 8, 9, 3, 10}};

    for (int s = 0; s < 3; s++) {
        // Fly-through story + stage: cutscenes kept, the 3D stage itself skipped.
        if (STAGE[s].preFly >= 0) {
            if (!playIntSequence(c, avs, gameDir, STAGE[s].preFly)) return 0;
            SDL_Log("playthrough: fly-through stage %d SKIPPED (treated as passed)", s);
        }
        char dat[64], b32[64], pos[64];
        std::snprintf(dat, sizeof dat, "%s/LEVEL%d.DAT", gameDir.c_str(), STAGE[s].level);
        std::snprintf(b32, sizeof b32, "%s/BIN/_LEV%d.B32", gameDir.c_str(), STAGE[s].level);
        std::snprintf(pos, sizeof pos, "%s/LEVEL%d.POS", gameDir.c_str(), STAGE[s].level);
        if (!fileExists(dat)) {
            SDL_Log("playthrough: %s missing (other CD?) - SKIPPING level %d", dat, STAGE[s].level);
            continue;
        }
        Level lvl;
        if (!lvl.load(b32, pos)) {
            SDL_Log("playthrough: level %d load failed, skipping", STAGE[s].level);
            continue;
        }

        bool advanced = false;
        while (!advanced) {
            if (!playIntSequence(c, avs, gameDir, STAGE[s].pre1)) return 0;
            if (STAGE[s].pre2 >= 0 && !playIntSequence(c, avs, gameDir, STAGE[s].pre2)) return 0;

            Fmv fmv;
            if (!fmv.open(dat)) {
                SDL_Log("playthrough: cannot open %s", dat);
                break;
            }
            int outcome = runLevelOnce(c, g, lvl, fmv, STAGE[s].level, 0);
            fmv.close();

            if (outcome == 0) return 0;  // user quit
            if (outcome == -1) {
                SDL_Log("playthrough: LEVEL %d COMPLETE (intermission stats screen TODO: LVL%d_MAN.LBM)",
                        STAGE[s].level, STAGE[s].level);
                if (!playIntSequence(c, avs, gameDir, STAGE[s].post)) return 0;
                advanced = true;
            } else {
                // fail (1) / out-of-time (2): ending reel, then retry the level.
                int which = (outcome == 2) ? -4 : (STAGE[s].level == 3 ? 5 : STAGE[s].level == 2 ? 4 : 2);
                SDL_Log("playthrough: level %d FAILED (outcome %d) -> ending %d, retrying", STAGE[s].level, outcome,
                        which);
                if (!playEnding(c, avs, gameDir, which)) return 0;
            }
        }
    }
    SDL_Log("playthrough: GAME COMPLETE (credits roll TODO: CREDITS.ANL over LVL0_003.LBM)");
    return 0;
}

// Seek a single segment (by .POS index) of a level's .DAT and play it standalone.
int runSegment(App& app, const std::string& gamedir, int level, int segIdx) {
    LevelPaths pp = levelPaths(gamedir, level);
    FILE* pf = std::fopen(pp.pos.c_str(), "rb");
    if (!pf) {
        std::fprintf(stderr, "cannot open .POS %s\n", pp.pos.c_str());
        return 1;
    }
    std::fseek(pf, (long)segIdx * 4, SEEK_SET);
    uint8_t b[4];
    uint32_t off = 0xffffffff;
    if (std::fread(b, 1, 4, pf) == 4)
        off = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    std::fclose(pf);
    if (off == 0xffffffff) {
        std::fprintf(stderr, "segment %d has no offset (0xffffffff)\n", segIdx);
        return 1;
    }
    Fmv fmv;
    if (!fmv.open(pp.dat)) {
        std::fprintf(stderr, "cannot open .DAT %s\n", pp.dat.c_str());
        return 1;
    }
    if (!fmv.seekSegment(off)) {
        std::fprintf(stderr, "seek to segment %d @0x%x failed (bad magic there?)\n", segIdx, off);
        return 1;
    }
    SDL_Log("playing segment %d @0x%x of %s", segIdx, off, pp.dat.c_str());
    return playStandalone(app, fmv);
}

// Play one FMV stream at <gamedir>/<relPath> (e.g. INTRO/3GL.AVS).
int playStandaloneFile(App& app, const std::string& gamedir, const std::string& relPath) {
    std::string path = gamedir + "/" + relPath;
    Fmv fmv;
    if (!fmv.open(path)) {
        std::fprintf(stderr, "failed to open/parse %s (bad magic or missing file)\n", path.c_str());
        return 1;
    }
    return playStandalone(app, fmv);
}

// Menu-driven launcher: adds a "Launch" menu to the bar, idles on a hint window,
// and dispatches the modes above when a menu item is picked, returning here when
// each mode finishes. Runs until the window is closed / Quit.
int runShell(App& app, const std::string& gamedir) {
    enum class Act { None, Playthrough, Play, Seg, Standalone };
    Act pending = Act::None;
    int level = 1;
    char nodeBuf[16] = "0x310";
    int segIdx = 0;
    char avsBuf[128] = "INTRO/3GL.AVS";
    bool inMode = false;

    app.setMenuHook([&] {
        // Disabled while a mode is running (its own loop drives frames then).
        if (ImGui::BeginMenu("Launch", !inMode)) {
            if (ImGui::MenuItem("Playthrough")) pending = Act::Playthrough;
            ImGui::Separator();
            ImGui::SetNextItemWidth(120);
            ImGui::SliderInt("Level", &level, 1, 3);
            ImGui::SetNextItemWidth(120);
            ImGui::InputText("Start node", nodeBuf, sizeof nodeBuf);
            if (ImGui::MenuItem("Play level")) pending = Act::Play;
            ImGui::Separator();
            ImGui::SetNextItemWidth(120);
            ImGui::InputInt("Segment", &segIdx);
            if (ImGui::MenuItem("Play segment")) pending = Act::Seg;
            ImGui::Separator();
            ImGui::SetNextItemWidth(200);
            ImGui::InputText("FMV path", avsBuf, sizeof avsBuf);
            if (ImGui::MenuItem("Play standalone")) pending = Act::Standalone;
            ImGui::EndMenu();
        }
    });

    while (app.running()) {
        app.beginFrame();
        ImGui::SetNextWindowPos(ImVec2(20, 40), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Creature Shock")) {
            ImGui::TextWrapped("Game data: %s", gamedir.c_str());
            ImGui::TextDisabled("Pick a mode from the Launch menu.");
        }
        ImGui::End();
        app.endFrame();

        if (pending != Act::None) {
            inMode = true;
            if (segIdx < 0) segIdx = 0;
            switch (pending) {
                case Act::Playthrough:
                    runPlaythrough(app, gamedir);
                    break;
                case Act::Play:
                    runInteractive(app, gamedir, level, (uint32_t)std::strtoul(nodeBuf, nullptr, 0));
                    break;
                case Act::Seg:
                    runSegment(app, gamedir, level, segIdx);
                    break;
                case Act::Standalone:
                    playStandaloneFile(app, gamedir, avsBuf);
                    break;
                default:
                    break;
            }
            inMode = false;
            pending = Act::None;
        }
    }
    app.setMenuHook(nullptr);
    return 0;
}
