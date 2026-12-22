// The light-gun scenes of levels 1 and 2 (op 0x305): a view wider than the screen that scrolls with the
// sight, enemies at a depth z, and shots that travel. Shots of the player start at 300 and gain 300 a frame,
// shots of the enemies come closer by 150 a frame.
#include "shoot.h"

#include <algorithm>
#include <memory>

namespace {

constexpr int GONE = -1;

struct Shot {
    int z = GONE, frame = 0, x = 0, y = 0;
};

struct Enemy {
    int z = GONE, x = 0, y = 0, anim = 0, frame = 0, health = 0;
};

struct Bang {
    int z = GONE, x = 0, y = 0, frame = 0;
    bool green = false;
    float scale = 1;
};

struct Prop {
    int z = GONE;
    Image image;
};

struct Anim {
    std::vector<Image> frames;
    float scale = 1;
};

class Scene {
  public:
    Scene(LevelRun& level, const Program& program) : level_(level), host_(level.host), program_(program) {}
    virtual ~Scene() = default;
    bool load();
    void run();

  protected:
    virtual void setup() = 0;
    virtual void tick() = 0;
    virtual void draw(const Enemy& e, const Image& i, float scale) = 0;

    LevelRun& level_;
    Host& host_;
    const Program& program_;
    std::string folder_;
    int near_ = 0, far_ = 0;  // palette halves: enemies, and backdrop
    Palette pal_{};
    Image back_;
    std::vector<Anim> anims_;
    std::array<Enemy, 14> enemies_;
    std::array<Shot, 4> shots_;
    std::array<Shot, 24> enemyShots_;
    std::array<Bang, 8> bangs_;
    std::array<Prop, 14> props_;
    int time_ = 0, left_ = 0, viewX_ = 0, viewY_ = 0;
    bool done_ = false, ok_ = true, keepPicture_ = false;

    void backdrop(const std::string& name);
    void colours(const std::string& name, int half);
    void anim(const std::string& name, int half);
    void prop(const std::string& name, int z);
    // Rows of {x, y, z, animation, time} in the program.
    void arrivals(uint32_t table, int count, int health, int shown);
    bool ended(const Enemy& e) const { return e.frame == (int)anims_[(size_t)e.anim].frames.size(); }
    static void start(Enemy& e, int anim) {
        e.anim = anim;
        e.frame = 0;
    }
    // Was it hit by a shot, or by the bomb? `depth` is the z at which the picture has its own size; 0 when the
    // game leaves the depth out of the test.
    double depth_ = 0;
    bool hit(Enemy& e);
    void remove(Enemy& e) {
        e.z = GONE;
        left_--;
    }
    void shoot(int x, int y, int z);
    void explode(int x, int y, int z, bool green, float scale);
    void hurt(int damage) { level_.hurt(damage, shield_); }
    int random() { return host_.random(); }

    void sprite(const Enemy& e, const Image& i, float scale) {
        host_.scr.drawScaled(i, e.x - viewX_, e.y - viewY_, scale);
    }
    void shadow(const Enemy& e, const Image& i, float scale, double y);

  private:
    bool shield_ = false;
    int banging_ = 0;
    void findNearest(int x, int y);
    std::vector<Image> bang_, greenBang_;
    Image shot_[3], enemyShot_[3];

    void upload(int half) {
        std::copy_n(pal_.begin() + half * 3, 384, host_.scr.dac.begin() + half * 3);
    }
};

void Scene::backdrop(const std::string& name) {
    ok_ = ok_ && loadBck(host_.data, folder_ + name + ".BCK", back_, far_);
    colours(name, far_);
}

void Scene::colours(const std::string& name, int half) {
    ok_ = ok_ && loadPaletteAt(host_.data, folder_ + name + ".PAL", pal_, half + 1);
}

void Scene::anim(const std::string& name, int half) {
    anims_.emplace_back();
    ok_ = ok_ && loadAni(host_.data, folder_ + name + ".ANI", anims_.back().frames, half);
}

void Scene::prop(const std::string& name, int z) {
    for (Prop& p : props_)
        if (p.z == GONE) {
            p.z = z;
            ok_ = ok_ && loadSpc(host_.data, folder_ + name + ".SPC", p.image, far_);
            return;
        }
}

void Scene::arrivals(uint32_t table, int count, int health, int shown) {
    for (int i = 0; i < count; i++) {
        uint32_t row = table + (uint32_t)i * 20;
        if (program_.at(row, 4) != time_) continue;
        enemies_[(size_t)i] = {program_.at(row, 2), program_.at(row), program_.at(row, 1), program_.at(row, 3), -1, health};
        level_.monsterShown += shown;
        level_.monsterShownMax += shown;
    }
}

bool Scene::hit(Enemy& e) {
    const Anim& a = anims_[(size_t)e.anim];
    if (e.frame < 0 || e.frame >= (int)a.frames.size()) return false;
    const Image& i = a.frames[(size_t)e.frame];
    float scale = depth_ != 0 ? a.scale * (float)(depth_ / e.z) : a.scale;
    bool hit = false;
    for (Shot& s : shots_) {
        if (s.z == GONE || e.z > s.z || s.z - 300 >= e.z) continue;
        int x = (int)(i.ax + (s.x - e.x) / (double)scale), y = (int)(i.ay + (s.y - e.y) / (double)scale);
        if (x < 0 || y < 0 || x >= i.w || y >= i.h || i.at(x, y) == 0) continue;
        hit = true;
        s.z = GONE;
    }
    if (level_.player.bombWindow > 0) {
        level_.player.bombWindow--;
        hit = true;
    }
    return hit;
}

void Scene::shoot(int x, int y, int z) {
    host_.audio.play(level_.sounds.enemyShot, 5);
    for (Shot& s : enemyShots_)
        if (s.z == GONE) {
            s = {z, 0, x, y};
            return;
        }
}

void Scene::explode(int x, int y, int z, bool green, float scale) {
    host_.audio.play(level_.sounds.blast, 4);
    for (Bang& b : bangs_)
        if (b.z == GONE) {
            b = {z, x, y, 0, green, scale};
            banging_++;
            return;
        }
}

void Scene::findNearest(int x, int y) {
    level_.aim = false;
    int best = 1 << 30;
    for (const Enemy& e : enemies_) {
        const Anim& a = anims_[(size_t)std::max(0, e.anim)];
        if (e.z == GONE || e.z >= best || e.frame < 0 || e.frame >= (int)a.frames.size()) continue;
        const Image& i = a.frames[(size_t)e.frame];
        float scale = depth_ != 0 ? a.scale * (float)(depth_ / e.z) : a.scale;
        int nearest = 1 << 30;
        for (int py = 0; py < i.h; py++)
            for (int px = 0; px < i.w; px++) {
                int d = (px - i.w / 2) * (px - i.w / 2) + (py - i.h / 2) * (py - i.h / 2);
                if (d >= nearest || i.at(px, py) == 0) continue;
                nearest = d;
                level_.aimX = e.x + (int)((px - i.ax) * scale) - x;
                level_.aimY = e.y + (int)((py - i.ay) * scale) - y;
            }
        best = e.z;
        level_.aim = true;
    }
}

// A black line under the feet, 70% of the picture's width.
void Scene::shadow(const Enemy& e, const Image& i, float scale, double y) {
    int edge = (int)(i.w * scale * 0.15);
    int from = e.x - viewX_ - (int)(i.ax * scale), to = from + (int)(i.w * scale) - edge, line = (int)y;
    if (line < 0 || line >= Screen::H) return;
    for (int x = std::max(0, from + edge); x <= std::min(Screen::W - 1, to); x++)
        host_.scr.px[(size_t)line * Screen::W + (size_t)x] = 0;
}

bool Scene::load() {
    const GameData& d = host_.data;
    near_ = level_.half;
    far_ = near_ ^ 0x80;
    if (!loadPalette(d, "PAL/DEFGAL.PAL", pal_)) return false;
    pal_[0] = pal_[1] = pal_[2] = 0;
    if (!loadPaletteAt(d, "PAL/BANG.PAL", pal_, near_ + 0x60)) return false;
    if (!loadAni(d, "SG2_1/BANG.ANI", bang_, near_ + 0x5f) || !loadAni(d, "SG1_0/GBANG.ANI", greenBang_, near_ + 0x5f))
        return false;
    setup();
    pal_[0] = pal_[1] = pal_[2] = 0;
    for (int i = 0; i < 3; i++) {
        std::string n = std::to_string(i) + ".SPC";
        ok_ = ok_ && loadSpc(d, "SPR/PBLAST" + n, shot_[i], near_ + 0x5f) &&
              loadSpc(d, "SPR/GBLAST" + n, enemyShot_[i], near_ + 0x5f);
    }
    return ok_ && back_.w >= Screen::W && back_.h >= Screen::H;
}

void Scene::run() {
    Player& p = level_.player;
    level_.fight = 2;
    level_.half = (uint8_t)far_;
    upload(far_);
    host_.setRate(18);
    host_.captureMouse(true);

    int x = back_.w / 2, y = back_.h / 2, pause = 0;
    viewX_ = x - 160;
    viewY_ = y - 100;
    struct Item {
        const int* z;
        std::function<void()> draw;
    };
    std::vector<Item> items;
    for (Prop& o : props_) items.push_back({&o.z, [this, &o] { host_.scr.draw(o.image, -viewX_, -viewY_); }});
    for (Shot& s : enemyShots_)
        items.push_back({&s.z, [this, &s] {
                             host_.scr.drawScaled(enemyShot_[s.frame], s.x - viewX_, s.y - viewY_, 400.0f / s.z);
                         }});
    for (Shot& s : shots_)
        items.push_back(
            {&s.z, [this, &s] { host_.scr.drawScaled(shot_[s.frame], s.x - viewX_, s.y - viewY_, 400.0f / s.z); }});
    for (Enemy& e : enemies_)
        items.push_back({&e.z, [this, &e] {
                             const Anim& a = anims_[(size_t)e.anim];
                             if (e.frame >= 0 && e.frame < (int)a.frames.size())
                                 draw(e, a.frames[(size_t)e.frame], a.scale);
                         }});
    for (Bang& b : bangs_)
        items.push_back({&b.z, [this, &b] {
                             auto& f = b.green ? greenBang_ : bang_;
                             host_.scr.drawScaled(f[(size_t)b.frame], b.x - viewX_, b.y - viewY_, b.scale);
                             if (++b.frame == (int)f.size()) {
                                 b.z = GONE;
                                 banging_--;
                             }
                         }});

    for (time_ = 0; p.health > 0; time_++) {
        Mouse m = host_.held();
        x = std::clamp(x + m.x - 160, 0, back_.w - 1);
        y = std::clamp(y + m.y - 100, 0, back_.h - 1);
        // The view follows once the sight is more than 50 pixels from its middle.
        auto follow = [](int at, int view, int half) {
            int off = at - view - half;
            return off > 50 ? view + (off - 50) / 4 : off < -50 ? view + (off + 50) / 4 : view;
        };
        viewX_ = std::clamp(follow(x, viewX_, 160), 0, back_.w - Screen::W);
        viewY_ = std::clamp(follow(y, viewY_, 100), 0, back_.h - Screen::H);

        shield_ = m.right && p.ammo > 0;
        if (shield_) p.ammo--;
        if (host_.takeBomb() && p.bombs > 0) {
            host_.audio.play(level_.sounds.bomb, 5);
            p.bombWindow = 5;
            p.bombs--;
        }
        if (m.left && !shield_ && p.ammo > 1 && pause == 0)
            for (Shot& s : shots_)
                if (s.z == GONE) {
                    host_.audio.play(level_.sounds.shot, 5);
                    s = {300, 0, x, y};
                    p.ammo -= 4;
                    p.shots++;
                    pause = 8;
                    break;
                }
        level_.recharge();
        if (pause > 0) pause--;

        for (Shot& s : shots_)
            if (s.z != GONE) {
                s.z += 300;
                s.frame = (s.frame + 1) % 3;
                if (s.z > 5000) s.z = GONE;
            }
        for (Shot& s : enemyShots_)
            if (s.z != GONE) {
                s.z -= 150;
                s.frame = (s.frame + 1) % 3;
                if (s.z >= 300) continue;
                s.z = GONE;
                // It lands where it was aimed at: only a sight close to that place gets hurt.
                if (p.health > 0 && (x - s.x) * (x - s.x) + (y - s.y) * (y - s.y) < 12101) hurt(1);
            }
        if (time_ != 0) tick();
        if (done_ && banging_ == 0) break;

        for (Shot& s : shots_)
            for (const Prop& o : props_) {
                if (s.z == GONE || o.z == GONE || o.z > s.z || s.z - 300 >= o.z) continue;
                int px = s.x + o.image.ax, py = s.y + o.image.ay;
                if (px >= 0 && py >= 0 && px < o.image.w && py < o.image.h && o.image.at(px, py) != 0) s.z = GONE;
            }

        if (time_ == 1) upload(near_);
        host_.scr.drawBackdrop(back_, viewX_, viewY_);
        std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return *a.z > *b.z; });
        for (const Item& i : items)
            if (*i.z != GONE) i.draw();
        level_.drawHud(0);
        host_.scr.draw(level_.sprites.cursor[shield_ ? 45 : 40], x - viewX_, y - viewY_);
        findNearest(x, y);
        host_.show();
    }
    host_.endFlash();
    host_.captureMouse(false);
    if (keepPicture_)
        host_.scr.drawBackdrop(back_, viewX_, viewY_);
    else
        host_.scr.clear();
    level_.fight = 0;
    level_.aim = false;
}

// ---- 500: the dock, with soldiers climbing in ----

class Dock : public Scene {
  public:
    using Scene::Scene;

  private:
    enum { Climb, Fall, FallShot, Fire, Jump, JumpIn, Walk, WalkEnd, WalkStart, Duck, DuckFire, Rise };

    void setup() override {
        folder_ = "SG1_0/";
        backdrop("DOCKBACK");
        for (const char* n : {"CLIMB", "FALL", "FALL2", "FIRE", "JUMP", "JUMP2", "W_CYC", "W_END", "W_STT", "DOWN",
                              "DFIRE", "UP"})
            anim(std::string("A1_") + n, near_);
        anims_[Climb].scale = anims_[JumpIn].scale = 2;
        colours("A1", near_);
        depth_ = 2500;
        left_ = level_.monsterShown = level_.monsterShownMax = 8;
    }

    void tick() override {
        arrivals(0x74b84, 8, 1, 1);
        for (Enemy& e : enemies_) {
            if (e.z == GONE) continue;
            double s = 2500.0 / e.z;
            e.frame++;
            if (ended(e)) {
                int next = e.anim, r = random();
                switch (e.anim) {
                    case Fall:
                    case FallShot:
                        explode((int)(e.x - s * 10), (int)(e.y + s * 35), e.z, true, 4000.0f / e.z);
                        level_.monsterShown--;
                        remove(e);
                        continue;
                    case Walk:
                        next = r & 0x80 ? Walk : WalkEnd;
                        break;
                    case WalkStart:
                        next = Walk;
                        break;
                    case Duck:
                        next = DuckFire;
                        break;
                    case DuckFire:
                        next = r & 0xc0 ? Rise : DuckFire;
                        break;
                    default:
                        r &= 0xc0;
                        next = r == 0x80 || e.z < 1900 ? Duck : r == 0x40 ? Fire : r == 0xc0 ? Jump : WalkStart;
                }
                start(e, next);
            }
            if ((e.anim == Jump || e.anim == Walk) && e.z > 1500) e.z -= 15;
            s = 2500.0 / e.z;
            if (e.anim == Fire && e.frame == 13) shoot((int)(e.x - s * 15), (int)(e.y - s * 8), e.z);
            if (e.anim == DuckFire && e.frame == 10) shoot((int)(e.x - s * 15), (int)(e.y + s * 4), e.z);
            if (e.anim != Fall && e.anim != FallShot && hit(e)) {
                level_.monsterShown--;
                if (--e.health == 0) start(e, Fall);
            }
        }
        done_ = left_ == 0;
    }

    void draw(const Enemy& e, const Image& i, float scale) override {
        float s = 2500.0f / e.z;
        shadow(e, i, s * scale, s * 35 + (e.y - viewY_));
        sprite(e, i, s * scale);
    }
};

// ---- 501 and 503: snappers that fly up to the glass, and a walker behind them ----

class Snappers : public Scene {
  public:
    Snappers(LevelRun& level, const Program& program, bool rocks) : Scene(level, program), rocks_(rocks) {}

  private:
    // 0-9 are the snapper's, the rest the walker's
    enum { Right = 1, Left = 2, Bite = 3, BigBite = 6, Hold = 8, LetGo = 9, Enter = 10, Shoot = 19, Dying = 20 };
    const bool rocks_;

    void setup() override {
        folder_ = rocks_ ? "SG1_3/" : "SG1_1/";
        backdrop(rocks_ ? "M13" : "M3");
        std::string own = folder_;
        folder_ = "SG1_1/";
        for (int i = 0; i < 7; i++) anim("SNAP_" + std::to_string(i), near_);
        anims_[BigBite].scale = 1.25f;
        anims_.resize(10);
        colours("SNAP", near_);
        folder_ = own;
        for (int i = 0; i < 11; i++) anim((rocks_ ? "ALIEN_" : "WASH_") + std::to_string(i), far_);
        if (rocks_) prop("M13_ROKS", 3000);
        left_ = 6;
    }

    int walk(const Enemy& e) {
        int n = (random() & 7) + 11;
        bool no = n == 12 || (n == 15 && e.x > 404) || (n == 16 && e.x < 76) || (n == 17 && e.x < 168) ||
                  (n == 18 && e.x > 312) || (n == 14 && e.z < 2000);
        return no ? (int)Shoot : n;
    }

    int fly(const Enemy& e) {
        int n;
        do n = random() & 7;
        while (n == e.anim);
        if (n == Left && e.x < 100) n = 5;
        if (n == Right && e.x > 380) n = 4;
        return n == 7 ? (int)Bite : n;
    }

    void tick() override {
        arrivals(rocks_ ? 0x74dc0 : 0x74c30, 6, 2, 2);
        for (Enemy& e : enemies_) {
            if (e.z == GONE) continue;
            e.frame++;
            if (ended(e)) {
                double s = 2500.0 / e.z;
                // Steps to the side are part of the pictures, and are made good before or after them.
                if (e.anim == 15) e.x = (int)(e.x + s * 38);
                if (e.anim == 17) e.x = (int)(e.x - s * 104);
                int next;
                if (e.anim == Dying) {
                    explode((int)(e.x - s * 10), (int)(e.y + s * 20), e.z, true, 3000.0f / e.z);
                    remove(e);
                    continue;
                }
                if (e.anim == 7 || e.anim == Hold)
                    next = Hold;
                else if (e.anim < Enter)
                    next = fly(e);
                else if (e.anim == Enter && rocks_)
                    next = 14;
                else if (e.anim == 11 || e.anim == 12)
                    next = random() & 0x80 && e.z > 2000 ? 12 : 13;
                else
                    next = walk(e);
                if (next == 16) e.x = (int)(e.x - s * 38);
                if (next == 18) e.x = (int)(e.x + s * 104);
                start(e, next);
            }
            if (e.anim == Right) e.x += 3;
            if (e.anim == Left) e.x -= 3;
            if (e.anim == 12 || e.anim == 14) e.z -= rocks_ ? 5 : 2;
            if ((e.anim == Bite && e.frame == 17) || (e.anim == BigBite && e.frame == 17) ||
                (e.anim == Hold && e.frame == 10))
                hurt(1);
            if (e.anim == Shoot && e.frame == 18) shoot(e.x, e.y, e.z);
            if (e.anim == Dying || !hit(e)) continue;
            if (e.anim == Hold) {
                start(e, LetGo);
                continue;
            }
            level_.monsterShown--;
            if (--e.health != 0) continue;
            if (e.anim < Enter) {
                explode(e.x, e.y, e.z, false, 1);
                remove(e);
            } else {
                e.x -= anims_[(size_t)e.anim].frames[(size_t)e.frame].ax;
                start(e, Dying);
                e.x += anims_[Dying].frames[0].ax;
            }
        }
        done_ = left_ == 0;
    }

    void draw(const Enemy& e, const Image& i, float scale) override {
        if (e.anim < Enter) return sprite(e, i, scale);
        float s = 2500.0f / e.z;
        shadow(e, i, s * scale, s * 20 + (e.y - viewY_));
        sprite(e, i, s * scale);
    }
};

// ---- 502: machines that come down on ropes ----

class Ropes : public Scene {
  public:
    using Scene::Scene;

  private:
    enum { WalkA, WalkB, FireLow = 4, Land = 5, Fold = 6, Burn = 7, Stop = 8, Aim, FireA, FireB, Down, Drop };
    static constexpr int FLOOR = 155;

    void setup() override {
        folder_ = "SG1_2/";
        backdrop("M12");
        for (const char* n : {"0", "1", "2", "3", "4", "7", "8", "8A", "5", "5A", "6", "6A", "9", "9"})
            anim(std::string("MAG_") + n, near_);
        colours("MAG", near_);
        depth_ = 2500;
        left_ = 8;
    }

    void tick() override {
        arrivals(0x74cb4, 8, 3, 6);
        for (Enemy& e : enemies_) {
            if (e.z == GONE) continue;
            double s = 2500.0 / e.z;
            e.frame++;
            if (ended(e)) {
                int next = e.anim;
                switch (e.anim) {
                    case Fold:
                        next = Burn;
                        break;
                    case Burn:
                        explode((int)(e.x + s * 10), (int)(e.y + s * 20), e.z, true, 4200.0f / e.z);
                        remove(e);
                        continue;
                    case Stop:
                        next = Aim;
                        break;
                    case Aim:
                    case FireB:
                        next = (random() & 0xc0) == 0 && e.y < FLOOR ? Down : FireA;
                        break;
                    case FireA:
                        next = FireB;
                        break;
                    case Down:
                        e.y += 2;
                        if (((random() & 7) == 0 && e.y > 70) || e.y >= FLOOR) next = Stop;
                        break;
                    case Drop:
                        e.y += 10;
                        if (e.y >= FLOOR) {
                            e.y = FLOOR;
                            next = Land;
                            e.health = 3;
                        }
                        break;
                    default:
                        next = e.z <= 1500 ? (int)FireLow : e.anim == WalkB ? (int)WalkA : (int)WalkB;
                }
                start(e, next);
            }
            if (e.anim == WalkA || e.anim == WalkB) e.z -= 10;
            s = 2500.0 / e.z;
            for (uint32_t row = 0x74d54; row < 0x74d54 + 6 * 16; row += 16)  // {animation, frame, dx, dy}
                if (program_.at(row) == e.anim && program_.at(row, 1) == e.frame)
                    shoot((int)(e.x - s * program_.at(row, 2)), (int)(e.y - s * program_.at(row, 3)), e.z);
            if (e.anim != Drop && e.anim != Fold && hit(e)) {
                level_.monsterShown--;
                if (--e.health == 0) start(e, e.anim >= Stop ? Drop : Fold);
            }
        }
        done_ = left_ == 0;
    }

    void draw(const Enemy& e, const Image& i, float scale) override {
        int x = e.x - viewX_;
        if (e.anim >= Stop && x >= 0 && x < Screen::W)
            for (int y = 0; y < std::min(e.y - 25, (int)Screen::H); y++) host_.scr.px[(size_t)(y * Screen::W + x)] = 0x7c;
        float s = 2500.0f / e.z;
        sprite(e, i, s * scale);
        shadow(e, i, s * scale, s * 19 + (FLOOR - viewY_));
    }
};

// ---- 504: a corridor with one creature. The levels never use it. ----

class Corridor : public Scene {
  public:
    using Scene::Scene;

  private:
    void setup() override {
        folder_ = "SG2_0/";
        backdrop("CORR");
        for (const char* n : {"2SPRI_1", "2SPRI_1A", "2SPRI_1B", "2SPRI_1C", "2SPRI_1D"}) anim(n, near_);
        colours("SPRITE", near_);
        keepPicture_ = true;
    }

    void tick() override {
        Enemy& e = enemies_[0];
        if (e.z == GONE) e = {1000, 0, 0, 0, -1, 1};
        e.frame++;
        if (ended(e)) {
            bool r = random() & 0x80;
            start(e, e.anim == 2 || e.anim == 3 ? (r ? 3 : 4) : (r ? 1 : 2));
        }
        const Image& i = anims_[(size_t)e.anim].frames[(size_t)e.frame];
        int f = e.frame;
        if ((e.anim == 1 && (f == 6 || f == 23 || f == 37 || f == 49)) ||
            (e.anim == 3 && (f == 11 || f == 20 || f == 37)))
            for (Shot& s : enemyShots_)
                if (s.z == GONE) {
                    s = {1000, 0, i.w / 2 - i.ax, i.h / 2 - i.ay};
                    break;
                }
        for (const Shot& s : shots_) {
            if (s.z == GONE || s.z <= 1000 || s.z - 300 >= 1000) continue;
            int x = s.x + i.ax, y = s.y + i.ay + 1;
            if (x >= 0 && y >= 0 && x < i.w && y < i.h && i.at(x, y) != 0) done_ = true;
        }
    }

    void draw(const Enemy&, const Image& i, float) override { host_.scr.draw(i, 0, 1); }
};

// ---- 505: jellyfish in the pipes ----

class Pipes : public Scene {
  public:
    using Scene::Scene;

  private:
    // 0 up, 1 right, 2 down, 3 left; 4-11 the bends between them; 12-19 stop, shoot and go on
    static constexpr uint32_t PATHS = 0x74e50, STARTS = 0x75000, NAMES = 0x75040, DEPTHS = 0x75074;
    struct Path {
        int x, y, z, way, next, pipe;
    };
    int path_[5] = {};
    bool busy_[6] = {};

    Path path(int i) const {
        uint32_t row = PATHS + (uint32_t)i * 24;
        return {program_.at(row),    program_.at(row, 1), program_.at(row, 2),
                program_.at(row, 3), program_.at(row, 4), program_.at(row, 5)};
    }
    int freePath() {
        for (;;)
            if (int p = program_.at(STARTS, random() & 15); !busy_[path(p).pipe]) return p;
    }

    void setup() override {
        folder_ = "SG2_1/";
        backdrop("PIPES");
        for (int i = 0; i < 20; i++) anim("JELLY_" + std::to_string(i), near_);
        colours("JELLY", near_);
        for (int i = 0; i < 13; i++) {
            std::string name = program_.text((uint32_t)program_.at(NAMES, i));
            prop(name.substr(0, name.find('.')), program_.at(DEPTHS, i));
        }
        left_ = 5;
    }

    void enter(Enemy& e, int i, int p) {
        path_[i] = p;
        busy_[path(p).pipe] = true;
        e.x = path(p).x;
        e.y = path(p).y;
        e.z = path(p).z;
        start(e, path(p).way);
    }

    void tick() override {
        for (int i = 0; i < 5; i++) {
            Enemy& e = enemies_[(size_t)i];
            if (e.z == GONE && time_ == 1) {
                enter(e, i, freePath());
                e.frame = -1;
                e.health = 4;
                level_.monsterShown += 4;
                level_.monsterShownMax += 4;
            }
            if (e.z == GONE) continue;
            e.frame++;
            bool out = false;
            if (ended(e)) {
                static constexpr int NEXT[20] = {0, 1, 2, 3, 1, 2, 3, 0, 3, 2, 1, 0, 13, 0, 15, 1, 17, 2, 19, 3};
                int next = NEXT[e.anim];
                Path end = path(path_[i] ^ 1);  // the two ends of a pipe follow each other
                if (e.anim == 0) out = (e.y -= 4) <= end.y;
                if (e.anim == 1) out = (e.x += 4) >= end.x;
                if (e.anim == 2) out = (e.y += 4) >= end.y;
                if (e.anim == 3) out = (e.x -= 4) <= end.x;
                if (e.anim < 4 && !out && (random() & 63) == 1) next = 12 + e.anim * 2;
                if (e.anim >= 12 && e.anim % 2 == 0) shoot(e.x, e.y, e.z);
                start(e, next);
            }
            if (out) {
                Path p = path(path_[i]);
                if (p.next == -1) {
                    busy_[p.pipe] = false;
                    enter(e, i, freePath());
                } else {
                    static constexpr int BEND[4][4] = {{0, 4, 0, 8}, {11, 1, 5, 1}, {2, 10, 2, 6}, {7, 3, 9, 3}};
                    int way = e.anim;
                    enter(e, i, p.next);
                    start(e, BEND[way & 3][path(p.next).way]);
                }
            }
            if (hit(e)) {
                level_.monsterShown--;
                if (--e.health == 0) {
                    explode(e.x, e.y, e.z, false, 1);
                    remove(e);
                }
            }
        }
        done_ = left_ == 0;
    }

    void draw(const Enemy& e, const Image& i, float scale) override { sprite(e, i, scale * 0.5f); }
};

// ---- 506: two hovering guards who throw boxes ----

class Throwers : public Scene {
  public:
    using Scene::Scene;

  private:
    enum { ThrowLeft, ThrowRight, Fall = 10, Box = 11 };

    void setup() override {
        folder_ = "SG2_2/";
        backdrop("THRWBACK");
        for (int i = 0; i <= 10; i++) {
            if (i == 7 || i == 9)
                anims_.emplace_back();
            else
                anim("HOVER_" + std::to_string(i), far_);
        }
        anim("BOX", far_);
        prop("FORE1", 3000);
        left_ = 2;
    }

    int move(const Enemy& e) {
        for (;;) {
            int n = random() & 15;
            if (n > 8 || n == 7 || (n < 3 && e.y < 150) || (n == 5 && e.y < 110) || (n == 6 && e.x > 260) ||
                (n == 8 && e.x < 220))
                continue;
            return n;
        }
    }

    void tick() override {
        arrivals(0x750b4, 2, 4, 4);
        for (Enemy& e : enemies_) {
            if (e.z == GONE) continue;
            e.frame++;
            if (ended(e)) {
                // How far each animation has carried them.
                static constexpr int DX[10] = {0, 0, 0, 0, 0, 0, 89, -89, -95, 95};
                static constexpr int DY[10] = {-63, -63, -125, 0, 45, -44, 38, -38, 38, -38};
                if (e.anim < 10) {
                    e.x += DX[e.anim];
                    e.y += DY[e.anim];
                }
                if (e.anim == Box) {
                    explode(e.x, e.y, e.z, false, 4);
                    hurt(8);
                    remove(e);
                    continue;
                }
                if (e.anim == Fall) {
                    if (e.y < 130) host_.audio.play(level_.sounds.enemyShot, 5);
                    remove(e);
                    continue;
                }
                if (e.anim > ThrowRight && e.y < 130) shoot(e.x, e.y, e.z);
                e.y = std::min(e.y, 175);
                start(e, move(e));
            }
            if ((e.anim == ThrowLeft && e.frame == 34) || (e.anim == ThrowRight && e.frame == 33))
                for (Enemy& box : enemies_)
                    if (box.z == GONE) {
                        box = {e.z, e.x + (e.anim == ThrowLeft ? -30 : 30), e.y - 63, Box, 0, 1};
                        left_++;
                        break;
                    }
            if (e.anim == Box) e.z -= 110;
            if (hit(e)) {
                level_.monsterShown--;
                if (--e.health != 0) continue;
                if (e.anim == Box) {
                    explode(e.x, e.y, e.z, false, 440.0f / e.z);
                    remove(e);
                } else {
                    start(e, Fall);
                }
            }
        }
        done_ = left_ == 0;
    }

    void draw(const Enemy& e, const Image& i, float) override {
        if (e.anim != Box) return host_.scr.draw(i, e.x - viewX_, e.y - viewY_);
        int arc = 39 - (e.z - 1850) * (e.z - 1850) / 70000;
        host_.scr.drawScaled(i, e.x - viewX_, e.y - arc - viewY_, 1750.0f / e.z);
    }
};

// ---- 507: pods over the landing field ----

class Pods : public Scene {
  public:
    using Scene::Scene;

  private:
    enum { Hover = 1, Left, Right, Near, Far, Fire };

    void setup() override {
        folder_ = "SG2_3/";
        backdrop("LAND");
        for (int i = 0; i < 7; i++) anim("POD_" + std::to_string(i), near_);
        colours("POD", near_);
        left_ = 6;
    }

    void tick() override {
        arrivals(0x750e8, 6, 2, 2);
        for (Enemy& e : enemies_) {
            if (e.z == GONE) continue;
            e.frame++;
            if (ended(e)) {
                int n = random() & 7;
                if (n == 0) n = Fire;
                if (n == 7 || (n == Left && e.x < 120) || (n == Right && e.x > 360) || (n == Near && e.z < 2500) ||
                    (n == Far && e.z > 4000))
                    n = Hover;
                start(e, n);
            }
            if (e.anim == Left) e.x -= 3;
            if (e.anim == Right) e.x += 3;
            if (e.anim == Near) e.z -= 20;
            if (e.anim == Far) e.z += 20;
            if (e.anim == Fire && e.frame == 12) shoot(e.x, e.y, e.z);
            if (hit(e)) {
                level_.monsterShown--;
                if (--e.health == 0) {
                    explode(e.x, e.y, e.z, false, 1);
                    remove(e);
                }
            }
        }
        done_ = left_ == 0;
    }

    void draw(const Enemy& e, const Image& i, float scale) override { sprite(e, i, scale * 2500 / e.z); }
};

// ---- 508: flying eyes in the gallery ----

class Eyes : public Scene {
  public:
    using Scene::Scene;

  private:
    enum { Hover, LeftA, LeftB, RightA, RightB, ComeA, ComeB };
    static constexpr uint32_t BOB = 0x751e4, CLIMB = 0x75220, SLIDE = 0x75298;  // steps by frame
    int climb_[6] = {};  // 1 up, 2 down

    void setup() override {
        folder_ = "SG2_4/";
        backdrop("GALLERY");
        for (int i = 0; i < 7; i++) anim("EYE_" + std::to_string(i), near_);
        colours("EYE", near_);
        prop("FORE", 1000);
        left_ = 6;
    }

    void tick() override {
        arrivals(0x7516c, 6, 4, 4);
        int pick = 1;  // the game keeps the last enemy's choice when this one makes none
        for (int i = 0; i < 6; i++) {
            Enemy& e = enemies_[(size_t)i];
            if (e.z == GONE) continue;
            e.frame++;
            if (ended(e)) {
                int next = e.anim + 1;
                if (e.anim != LeftA && e.anim != RightA && e.anim != ComeA) {
                    pick = random() & 3;
                    if ((pick == LeftA && e.x < 150) || (pick == RightA && e.x > 330) || pick == LeftB) pick = Hover;
                    next = pick;
                }
                if (pick == Hover) {
                    pick = random() & 3;
                    climb_[i] = pick == 1 && e.y > 80 ? 1 : pick == 2 && e.y < 120 ? 2 : 0;
                }
                start(e, next);
            }
            if (e.anim == Hover && climb_[i] != 0)
                e.y += climb_[i] == 1 ? -program_.at(CLIMB, e.frame) : program_.at(CLIMB, e.frame);
            else if (e.anim < ComeA)
                e.y += program_.at(BOB, e.frame % 15);
            if (e.anim == LeftA) e.x -= program_.at(SLIDE, e.frame);
            if (e.anim == LeftB) e.x -= program_.at(SLIDE, 29 - e.frame);
            if (e.anim == RightA) e.x += program_.at(SLIDE, e.frame);
            if (e.anim == RightB) e.x += program_.at(SLIDE, 29 - e.frame);
            if (e.anim == ComeA || e.anim == ComeB) e.z -= 60;
            if (e.anim == Hover && (e.frame == 5 || e.frame == 20)) shoot(e.x, e.y, e.z);
            if (hit(e)) {
                level_.monsterShown--;
                if (--e.health == 0) {
                    explode(e.x, e.y, e.z, false, 1);
                    remove(e);
                }
            }
        }
        done_ = left_ == 0;
    }

    void draw(const Enemy& e, const Image& i, float scale) override { sprite(e, i, scale * 1500 / e.z); }
};

}  // namespace

void runShootStage(LevelRun& l, const Program& p, int stage) {
    if (!p.ok()) return;  // their tables are in SHOCK.EXE
    std::unique_ptr<Scene> s;
    switch (stage) {
        case 0:
            s = std::make_unique<Dock>(l, p);
            break;
        case 1:
        case 3:
            s = std::make_unique<Snappers>(l, p, stage == 3);
            break;
        case 2:
            s = std::make_unique<Ropes>(l, p);
            break;
        case 4:
            s = std::make_unique<Corridor>(l, p);
            break;
        case 5:
            s = std::make_unique<Pipes>(l, p);
            break;
        case 6:
            s = std::make_unique<Throwers>(l, p);
            break;
        case 7:
            s = std::make_unique<Pods>(l, p);
            break;
        case 8:
            s = std::make_unique<Eyes>(l, p);
            break;
        default:
            return;
    }
    l.monsterShown = l.monsterShownMax = 0;
    if (!s->load()) {
        SDL_Log("light-gun scene %d: files missing", 500 + stage);
        return;
    }
    s->run();
}
