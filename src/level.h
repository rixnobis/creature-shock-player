// The walking levels.
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <vector>

#include "fmv.h"
#include "graph.h"
#include "host.h"
#include "program.h"

struct LevelStats {
    int shots = 0, hits = 0;
    uint32_t millis = 0;
};

enum class Outcome { Complete = -1, Running = 0, Died = 1, OutOfTime = 2 };

// What the walking levels and their light-gun scenes share.
struct Player {
    int health = 0, maxHealth = 0;
    int ammo = 0, maxAmmo = 32;     // what the panel calls 100%
    int ammoLimit = 32;             // what it recharges to
    int rechargeEvery = 2, rechargeTick = 0;
    int bombs = 3, bombWindow = 0;
    int shots = 0, hits = 0;
};

struct Sprites {
    Image panel, panelA, bomb, blast[4], gun, playerIcon, monsterIcon;
    Image fightMonster[4], fightGun[2], fightMan[2];
    Image compass[16], digits[11], monster[6], player[7];
    std::vector<Image> cursor;  // ARROW2.ANL
    bool load(const GameData& d);
};

struct Sounds {
    Sound enemyShot, shot, shield, hit, blast, bomb, grunt[8];
    void load(const Audio& a);
};

class LevelRun {
  public:
    LevelRun(Host& host, const Program& program, int difficulty, int level);  // difficulty: 0 easy, 1 medium, 2 hard
    bool load();
    Outcome run(uint32_t startNode = 0);

    Host& host;
    const int level;
    Graph graph;
    Player player;
    Sprites sprites;
    Sounds sounds;
    LevelStats stats() const { return {player.shots, player.hits, elapsed_}; }

    // State, open to the debug window, the map and the tests.
    uint32_t node = 0, returnNode = 0;
    int video = -1, frame = 0, videoFrames = 0;
    bool interactive = true;
    std::array<int, 4> monsterHealth{}, monsterDamage{}, monsterLimit{};
    int fight = 0;            // the player can shoot: 1 in a video, 2 in a light-gun scene
    bool ownHealth = false;   // each target has its own health; otherwise the first is shared
    int beaten = -1;          // the target beaten during the last video
    std::vector<uint16_t> flags;
    std::vector<uint8_t> plays;
    struct AmbushRule {
        bool returnHere;
        int video, instead;
        uint32_t to;
        int used;
    };
    std::vector<AmbushRule> ambushes;
    int ambushChance = 0xa0;  // out of 256, up 4 with every video, 0 after an ambush
    int timer = 0;
    uint32_t zones = 0, click = 0;
    bool leaving = false;     // level 2: the base is about to blow up
    int countdown = 0;
    int facing = 0, facingBefore = 0, threat = 0, threatBefore = 0, turn = 0;
    int hudMode = 0, hudTick = 0;
    int monsterShown = 0, monsterShownMax = 0xff;  // the number beside the monster on the panel
    Outcome outcome = Outcome::Running;
    Fmv fmv;
    std::function<void(uint32_t node)> onNode;

    // In a light-gun scene: how far the nearest enemy is from the sight, for whoever plays without looking.
    bool aim = false;
    int aimX = 0, aimY = 0;

    // Shared with the light-gun scenes.
    void recharge();
    void setHud(int mode) {
        hudMode = mode;
        hudTick = 0;
    }
    void drawHud(int frame);
    void hurt(int damage, bool shielded);
    uint8_t half = 0;  // palette half of the video on screen

  private:
    const Program& program_;
    const int difficulty_;
    std::shared_ptr<DataFile> dat_;
    uint32_t started_ = 0, elapsed_ = 0;
    bool endVideo_ = false;
    bool shield_ = false;
    int shieldFrame_ = 0;
    int cursor_ = 0, cursorTo_ = 0;
    int blast_ = 0, blastX_ = 0, blastY_ = 0;
    int damage_ = 0;
    bool clickWaiting_ = false;
    int clickX_ = 0, clickY_ = 0;
    decltype(Screen::px) clean_{};  // the picture without panel and cursor

    int scan();
    void act(int index);
    void playVideo(int index);
    void present();
    void before();
    void after();
    void input();
    void turnCursor(uint32_t zone);
    int targetAt(int x, int y) const;
    int lastTarget() const;
    void strike(int target);
    int compassFrame() const;
    int shortestTurn() const;
    void number(int value, int max, int slot);
    void readFacing();
    void noLimits();
};
