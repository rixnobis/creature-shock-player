#include "level.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "shoot.h"

namespace {

constexpr int PANEL_X = 319, PANEL_Y = 147;

// ARROW2.ANL: 0-19 arrows, 20-39 the same dimmed, then the sights and the shield.
constexpr int DIMMED = 20, SIGHT = 40, SIGHT_ON_TARGET = 41, SHIELD_FIRST = 43, SHIELD_LAST = 45;

// A shot covers these points around the sight: all of them on easy, 9 on medium, 1 on hard.
constexpr int SPREAD[21][2] = {{0, 0},  {-1, 0}, {1, 0},   {0, -1}, {-1, -1}, {1, -1}, {0, 1},
                               {-1, 1}, {1, 1},  {-2, 0},  {2, 0},  {-2, -1}, {2, -1}, {-2, 1},
                               {2, 1},  {0, -2}, {-1, -2}, {1, -2}, {0, 2},   {-1, 2}, {1, 2}};
constexpr int SPREAD_BY_DIFFICULTY[3] = {21, 9, 1};
constexpr int HEALTH[3] = {70, 50, 30};
constexpr int RECHARGE[3] = {2, 2, 3};

// Tunes by the number in op 0x0004.
const char* const TUNES[] = {"B1G", "B6G", "F1J", "F2J", "W1G", "W3G", "W4G", "B2G", "F4J",
                             "B7G", "W1K", "W8K", "F3J", "W9G", "W2K", "W3K", "W4K", "F1K",
                             "B8G", "F2K", "F3K", "W15G", "W12G", "W13G"};

constexpr int NO_LIMIT = 0xff;

}  // namespace

bool Sprites::load(const GameData& d) {
    auto spr = [&](const std::string& name, Image& out) { return loadSpr(d, "SPR/" + name + ".SPR", out); };
    static const char hex[] = "0123456789ABCDEF";
    bool ok = spr("PANEL", panel) && spr("PANEL_A", panelA) && spr("BOMB", bomb) && spr("DP_GUN", gun) &&
              spr("DP_PLY", playerIcon) && spr("DP_MON", monsterIcon);
    for (int i = 0; i < 4; i++) ok = ok && spr("BLAST" + std::to_string(i + 1), blast[i]);
    for (int i = 0; i < 4; i++) ok = ok && spr("DS_MON" + std::to_string(i), fightMonster[i]);
    for (int i = 0; i < 2; i++) ok = ok && spr("DS_GUN" + std::to_string(i), fightGun[i]);
    for (int i = 0; i < 2; i++) ok = ok && spr("DS_MAN" + std::to_string(i), fightMan[i]);
    for (int i = 0; i < 16; i++) ok = ok && spr(std::string("DIR") + hex[i], compass[i]);
    for (int i = 0; i < 11; i++) ok = ok && spr(std::string("NUM") + hex[i], digits[i]);
    for (int i = 0; i < 6; i++) ok = ok && spr("DP_MON" + std::to_string(i), monster[i]);
    for (int i = 0; i < 7; i++) ok = ok && spr("DP_PLY" + std::to_string(i), player[i]);
    return ok && loadAnl(d, "BRIEF/ARROW2.ANL", cursor, 46);
}

void Sounds::load(const Audio& a) {
    enemyShot = a.loadVoc("VOC/LASR_NME.VOC");
    shot = a.loadVoc("VOC/LASR_SLF.VOC");
    shield = a.loadVoc("VOC/SHIELD.VOC");
    hit = a.loadVoc("VOC/EXP1.VOC");
    blast = a.loadVoc("VOC/EXP0.VOC");
    bomb = a.loadVoc("VOC/LSR_SLF.VOC");
    for (int i = 0; i < 8; i++) grunt[i] = a.loadVoc("VOC/PGRUNT" + std::to_string(i) + ".VOC");
}

LevelRun::LevelRun(Host& h, const Program& program, int difficulty, int n)
    : host(h), level(n), program_(program), difficulty_(std::clamp(difficulty, 0, 2)) {}

bool LevelRun::load() {
    if (!graph.load(host.data, level) || !sprites.load(host.data)) return false;
    dat_ = host.data.open("LEVEL" + std::to_string(level) + ".DAT");
    sounds.load(host.audio);
    Palette pal;
    if (!dat_ || !loadPalette(host.data, "PAL/DEFAULT.PAL", pal)) return false;
    std::copy_n(pal.begin(), pal.size(), host.scr.dac.begin());

    player = {};
    player.health = player.maxHealth = HEALTH[difficulty_];
    player.ammo = player.maxAmmo;
    player.rechargeEvery = RECHARGE[difficulty_];
    flags.assign(0x8000, 0);
    plays.assign(0x8000, 0);
    noLimits();
    return true;
}

// ---- the map ----

Outcome LevelRun::run(uint32_t start) {
    host.setRate(15);
    host.scr.clear();
    node = start;
    zones = graph.zones(node);
    started_ = host.millis();
    while (outcome == Outcome::Running) {
        if (onNode) onNode(node);
        int index = scan();
        if (index < 0) {
            // Nothing to do until the player clicks somewhere: the last picture stays.
            turn = 0;
            before();
            present();
            after();
        } else {
            act(index);
        }
        if (clickWaiting_) {
            clickWaiting_ = false;
            click = Graph::zoneAt(clickX_, clickY_, zones);
        }
        if (leaving && countdown == 0) outcome = Outcome::OutOfTime;
    }
    elapsed_ = host.millis() - started_;
    host.audio.stopMusic();
    host.audio.stopSounds();
    return outcome;
}

// Runs the node's entries and returns the one to follow, or -1.
int LevelRun::scan() {
    int pick = -1, fewest = 0xff;
    turn = 3;
    if (timer > 0) timer--;
    for (int i = 0;; i++) {
        Graph::Entry e = graph.at(node, i);
        size_t p = (uint16_t)e.param & 0x7fff;
        auto byte = [&](int k) { return (int)((uint32_t)e.operand >> k * 8 & 0xff); };
        auto take = [&](bool yes) {
            if (yes) pick = i;
        };
        switch (e.op) {
            case op::End:
                return pick;
            case op::LevelDone:
                if (level == 2 && !leaving) {
                    leaving = true;
                    countdown = 9999;
                } else {
                    outcome = Outcome::Complete;
                }
                break;
            case op::Tune:
                if (p < std::size(TUNES)) host.audio.playMusic(TUNES[p]);
                break;
            case op::Scene:
            case op::Play:
                take(true);
                break;
            case op::Zone:
            case 0x102:
            case 0x104:
            case 0x108:
            case 0x110:
            case 0x120:
            case 0x140:
                if (click != e.op) break;
                click = op::Play;
                if (e.op == 0x102 || e.op == 0x108) turn = 2;
                if (e.op == 0x104 || e.op == 0x110) turn = 1;
                if (e.op == 0x120 || e.op == 0x140) turn = 0;
                take(true);
                break;
            case op::MonsterHealth:
                for (int k = 0; k < 4; k++) monsterHealth[k] = byte(k);
                fight = 1;
                ownHealth = e.param != 0;
                break;
            case op::MonsterDamage:
                for (int k = 0; k < 4; k++) monsterDamage[k] = byte(k);
                break;
            case op::MonsterLimit:
                for (int k = 0; k < 4; k++) monsterLimit[k] = byte(k);
                break;
            case op::MonsterGone:
                noLimits();
                break;
            case op::MonsterHeal:
                for (int k = 0; k < 4; k++) monsterHealth[k] += byte(k);
                break;
            case op::MonsterMask:
                for (int k = 0; k < 4; k++) monsterHealth[k] &= byte(k);
                break;
            case op::Vary:
                if (plays[p] < fewest) {
                    fewest = plays[p];
                    take(true);
                }
                break;
            case op::IfDead:
                take(player.health == 0);
                break;
            case op::IfDeadNow:
                if (player.health == 0) click = op::Play;
                take(player.health == 0);
                break;
            case op::IfBeaten:
            case op::IfBeatenEnd:
                take(beaten != -1);
                break;
            case op::Fail:
            case op::ShootStage:
                click = op::Play;
                take(true);
                break;
            case op::IfBeaten0:
            case op::IfBeaten0 + 1:
            case op::IfBeaten0 + 2:
            case op::IfBeaten0 + 3:
                take(beaten == e.op - op::IfBeaten0);
                break;
            case op::SkipIfSet:
                if (flags[p] != 0) i++;
                break;
            case op::SkipIfClear:
                if (flags[p] == 0) i++;
                break;
            case op::SetFlag:
                flags[p] = (uint16_t)e.operand;
                break;
            case op::SetTimer:
                timer = e.param;
                break;
            case op::IfTimer:
                take(timer == 0);
                break;
            case op::PickUp:
                if (e.param == 0) {
                    player.ammoLimit = player.ammoLimit * 3 / 2;
                    setHud(1);
                } else {
                    player.health = player.maxHealth;
                    setHud(2);
                }
                break;
            case op::Ambush:
            case op::AmbushReturn: {
                Graph::Entry to = graph.at(node, ++i);
                ambushes.push_back({e.op == op::AmbushReturn, e.param, to.param, (uint32_t)to.operand, 0});
                break;
            }
        }
    }
}

void LevelRun::act(int index) {
    const Graph::Entry e = graph.at(node, index);
    interactive = e.op != op::Scene && e.op != op::Fail && e.op != op::IfDead;
    int next = e.param;
    switch (e.op) {
        case op::Vary:
            plays[(uint16_t)e.param & 0x7fff]++;
            break;
        case op::IfBeaten:
        case op::IfBeatenEnd:
            noLimits();
            break;
        case op::Fail:
        case op::IfDead:
            outcome = Outcome::Died;
            break;
        case op::ShootStage:
            runShootStage(*this, program_, e.param - 500);
            host.setRate(15);
            next = -1;
            break;
        case op::IfBeaten0:
        case op::IfBeaten0 + 1:
        case op::IfBeaten0 + 2:
        case op::IfBeaten0 + 3: {
            // The game compares the first target's health with the target's number here, where it probably
            // meant to say which target is gone.
            int k = e.op - op::IfBeaten0;
            if (monsterHealth[0] == k) monsterLimit[k] = NO_LIMIT;
            break;
        }
    }

    bool ambushed = false;
    ambushChance += 4;
    if ((host.random() & 0xff) < ambushChance) {
        AmbushRule* rule = nullptr;
        for (AmbushRule& a : ambushes)
            if (a.video == next && (!rule || a.used < rule->used)) rule = &a;
        if (rule) {
            next = rule->instead;
            if (rule->to != 0xffff) {
                returnNode = rule->returnHere ? node : (uint32_t)e.operand;
                node = rule->to;
                ambushChance = 0;
                ambushed = true;
            }
            rule->used++;
        }
    }
    if (!ambushed) {
        node = e.operand == 0xffff ? returnNode : (uint32_t)e.operand;
        zones = graph.zones(node);
        readFacing();
    }
    if (turn == 3) turn = shortestTurn();
    if (next != -1) playVideo(next);
    facingBefore = facing;
    threatBefore = threat;
}

// The end of the node's list says where the player looks there, and how close the monster feels.
void LevelRun::readFacing() {
    int i = 0;
    while (graph.at(node, i).op != op::End) i++;
    Graph::Entry e = graph.at(node, i);
    if (e.param == -1) return;
    facing = e.param & 0x0f;
    if (e.operand == 0xffff || flags[(uint32_t)e.operand & 0x7fff] != 0) threat = e.param & 0xf0;
}

void LevelRun::noLimits() {
    fight = 0;
    monsterLimit.fill(NO_LIMIT);
}

// ---- videos ----

void LevelRun::playVideo(int index) {
    beaten = -1;
    video = index;
    uint32_t at = graph.video(index);
    if (at != 0xffffffff) {
        frame = 0;
        half ^= 0x80;
        endVideo_ = false;
        if (fmv.open(dat_, at, half)) {
            host.audio.beginVideo();
            videoFrames = fmv.frames();
            while (!endVideo_ && fmv.step(host.scr)) {
                host.audio.queueVideo(fmv.sound());
                damage_ = fmv.damage();
                before();
                present();
                after();
            }
        }
    }
    host.endFlash();
}

void LevelRun::present() {
    host.show();
    frame++;
}

// Everything that goes on top of the picture for one frame.
void LevelRun::before() {
    clean_ = host.scr.px;
    recharge();
    if (countdown > 0) countdown--;
    drawHud(frame);
    input();

    if (host.takeBomb() && player.bombWindow == 0 && player.bombs > 0 && interactive) {
        host.audio.play(sounds.bomb, 5);
        player.bombWindow = 6;
        player.bombs--;
    }
    if (blast_ == 2 || player.bombWindow > 0) {
        int target = player.bombWindow > 0 ? lastTarget() : targetAt(blastX_, blastY_);
        if (target != -1) strike(target);
        if (player.bombWindow > 0) player.bombWindow--;
    }
    if (damage_ != 0) {
        hurt(damage_, shield_);
        if (!shield_) setHud(2);
        damage_ = 0;
    }
}

void LevelRun::after() {
    host.scr.px = clean_;
    if (interactive && blast_ == 5) blast_ = 0;
}

void LevelRun::hurt(int damage, bool shielded) {
    if (shielded) {
        host.audio.play(sounds.shield, 6);
        host.flashShield();
        return;
    }
    host.audio.play(sounds.grunt[host.random() & 7], 6);
    host.flashHurt();
    player.health = std::max(0, player.health - damage);
}

void LevelRun::recharge() {
    if (++player.rechargeTick <= player.rechargeEvery) return;
    player.rechargeTick = 0;
    if (player.ammo < player.ammoLimit && ++player.ammo == player.ammoLimit) setHud(1);
}

// ---- shooting ----

int LevelRun::targetAt(int x, int y) const {
    for (int i = 0; i < SPREAD_BY_DIFFICULTY[difficulty_]; i++)
        for (int k = 0; k < 4; k++)
            if (fmv.targets()[k].hit(x + SPREAD[i][0], y + SPREAD[i][1])) return k;
    return -1;
}

int LevelRun::lastTarget() const {
    int found = -1;
    for (int k = 0; k < 4; k++)
        if (fmv.targets()[k].bits) found = k;
    return found;
}

void LevelRun::strike(int target) {
    if (fight) {
        host.audio.play(sounds.hit, 4);
        int k = ownHealth ? target : 0;
        monsterHealth[k] = std::max(0, monsterHealth[k] - monsterDamage[target]);
        if (monsterLimit[k] != NO_LIMIT && monsterHealth[k] <= monsterLimit[k]) {
            endVideo_ = true;
            beaten = target;
        }
        if (player.bombWindow == 0) player.hits++;
    }
    const Fmv::Target& t = fmv.targets()[target];
    for (int y = std::max(0, t.y); y < std::min(Screen::H, t.y + t.h); y++)
        for (int x = std::max(0, t.x); x < std::min(Screen::W, t.x + t.w); x++)
            if (t.hit(x, y)) host.scr.px[(size_t)y * Screen::W + x] = 0xff;
    setHud(0);
}

// ---- mouse ----

void LevelRun::input() {
    if (!interactive) {
        if (host.clicked().right && frame > 10) endVideo_ = true;
        return;
    }
    Mouse m = host.held();
    auto cursor = [&](int i) { host.scr.draw(sprites.cursor[i], m.x, m.y); };

    shield_ = m.right && player.ammo > 0;
    if (shield_) {
        shieldFrame_ = shieldFrame_ == 0 ? SHIELD_FIRST : std::min(shieldFrame_ + 1, SHIELD_LAST);
        cursor(shieldFrame_);
        player.ammo--;
    } else {
        shieldFrame_ = 0;
        uint32_t here = Graph::zoneAt(m.x, m.y, zones);
        if (m.left && frame > 5 && here != 0) {
            clickWaiting_ = true;
            clickX_ = m.x;
            clickY_ = m.y;
        }
        // While a video plays the ways out only show near its end, except in a fight.
        if (clickWaiting_)
            turnCursor(Graph::zoneAt(clickX_, clickY_, zones));
        else
            turnCursor(frame < videoFrames - 25 && !fight ? 0 : here);

        if (!fight || here != 0) {
            cursor(cursor_ + ((frame & 4) == 0 && !clickWaiting_ ? DIMMED : 0));
        } else {
            if (m.left && blast_ == 0 && player.ammo > 1) {
                blast_ = 1;
                blastX_ = m.x;
                blastY_ = m.y;
                player.ammo -= 4;  // two or three are enough for a shot, and it then goes below zero
                host.audio.play(sounds.shot, 5);
                player.shots++;
            }
            if (m.left && player.ammo == 0) setHud(1);
            cursor(targetAt(m.x, m.y) == -1 ? SIGHT : SIGHT_ON_TARGET);
        }
    }
    if (blast_ != 0) {
        if (blast_ <= 4) host.scr.draw(sprites.blast[blast_ - 1], blastX_, blastY_);
        blast_++;
    }
}

// The arrow turns one step a frame: 0-15 around the clock, 16-17 back, 18-19 forward. It spins with no way
// to point at.
void LevelRun::turnCursor(uint32_t zone) {
    auto tilt = [&](int first) {
        if (cursor_ == first + 1) return;
        if (cursor_ == first)
            cursorTo_ = cursor_ = first + 1;
        else if (cursor_ == 0)
            cursorTo_ = cursor_ = first;
        else
            cursorTo_ = 0;
    };
    switch (zone) {
        case 0x101:
            cursorTo_ = 0;
            break;
        case 0x102:
            cursorTo_ = 12;
            break;
        case 0x104:
            cursorTo_ = 4;
            break;
        case 0x108:
            cursorTo_ = 14;
            break;
        case 0x110:
            cursorTo_ = 2;
            break;
        case 0x120:
            tilt(18);
            break;
        case 0x140:
            tilt(16);
            break;
        default:
            cursorTo_ = (cursor_ + 1) & 15;
    }
    if (cursorTo_ == cursor_) return;
    if (cursor_ == 18 || cursor_ == 16)
        cursor_ = 0;
    else if (cursor_ == 19 || cursor_ == 17)
        cursor_--;
    else if (((cursor_ - cursorTo_) & 15) < ((cursorTo_ - cursor_) & 15))
        cursor_ = (cursor_ - 1) & 15;
    else
        cursor_ = (cursor_ + 1) & 15;
}

// ---- panel ----

int LevelRun::shortestTurn() const {
    if (facing == facingBefore) return 0;
    int right = (facing - facingBefore) & 15, left = 16 - right;
    return left < right ? 2 : 1;
}

int LevelRun::compassFrame() const {
    int at = facing;
    if (videoFrames != 0) {
        if (turn == 1) {
            int to = facing < facingBefore ? facing + 16 : facing;
            at = facingBefore + frame * (to - facingBefore + 1) / videoFrames;
        } else if (turn == 2) {
            int from = facingBefore < facing ? facingBefore + 16 : facingBefore;
            at = facingBefore + frame * (facing - from - 1) / videoFrames;
        }
    }
    return at & 15;
}

void LevelRun::drawHud(int f) {
    if (!interactive) return;
    Screen& s = host.scr;
    s.draw(sprites.panel, PANEL_X, PANEL_Y);
    s.draw(sprites.panelA, PANEL_X, PANEL_Y);
    for (int i = 0; i < 3; i++)
        if (player.bombs > i) s.draw(sprites.bomb, 263, 184 - i * 14);
    s.draw(sprites.compass[compassFrame()], 220, 172);
    hudTick++;

    bool blink = (hudTick & 4) != 0;
    if (fight) {
        if (fight == 1) {
            monsterShown = monsterHealth[0] + monsterHealth[1] + monsterHealth[2] + monsterHealth[3];
            monsterShownMax = 0xff;
        }
        s.draw(sprites.fightMonster[hudTick / 2 & 3], 272, 156);
        s.draw(sprites.fightMan[blink && player.health < player.maxHealth >> 2], 272, 168);
        s.draw(sprites.fightGun[blink && player.ammo < player.maxAmmo >> 2], 272, 182);
        number(monsterShown, monsterShownMax, 2);
        number(player.health, player.maxHealth, 3);
        number(player.ammo, player.maxAmmo, 4);
        return;
    }
    switch (hudMode) {
        case 0: {
            int t = threat;
            if (f < videoFrames) t = threatBefore + (threat - threatBefore) * f / videoFrames;
            monsterShown = t + (host.random() & 7) - 4;
            monsterShownMax = 0xff;
            s.draw(sprites.monster[hudTick / 2 % 6], 272, 157);
            s.draw(sprites.monsterIcon, 284, 157);
            number(monsterShown, monsterShownMax, 1);
            if (hudTick == 90) setHud(2);
            break;
        }
        case 1:
            s.draw(sprites.gun, 270, 158);
            number(player.ammo, player.maxAmmo, 1);
            if (hudTick == 30) setHud(0);
            break;
        case 2:
            s.draw(sprites.player[blink ? (100 - player.health * 100 / player.maxHealth) / 15 : 0], 272, 157);
            s.draw(sprites.playerIcon, 284, 157);
            number(player.health, player.maxHealth, 1);
            if (hudTick == 30) setHud(leaving ? 3 : 0);
            break;
        case 3:
            s.draw(sprites.compass[countdown >> 2 & 15], 284, 167);
            number(countdown, 1, 0);
            if (hudTick == 30) setHud(0);
            break;
    }
}

void LevelRun::number(int value, int max, int slot) {
    static constexpr int AT[5][2] = {{272, 179}, {264, 179}, {271, 157}, {271, 168}, {271, 179}};
    if (max == 0) return;
    int n = std::max(0, value), x = AT[slot][0], y = AT[slot][1];
    if (slot != 0) n = n * 100 / max;
    int d[4] = {n / 1000 % 10, n / 100 % 10, n / 10 % 10, n % 10};
    bool on = false;
    for (int i = 0; i < 4; i++) {
        on |= d[i] != 0 || i == 3;
        if (on) host.scr.draw(sprites.digits[d[i]], x + i * 7, y);
    }
    if (slot == 1) host.scr.draw(sprites.digits[10], x + 28, y);
}
