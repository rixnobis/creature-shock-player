// A flying mission from start to end, and what every mission needs: colours, sounds and tables.
#include "pilot.h"
#include "stage.h"

#include <cmath>
#include <cstdio>

namespace fly {
namespace {

constexpr u32 ScreenBytes = 64000;
constexpr i32 ClockPerTime = 36;  // the machine's clock (1193180 Hz) runs this much faster than ours
constexpr i32 FirstFrame = 0x444;
constexpr i32 LongestFrame = 0x4000;

FLY_VAR(i32, stageCopy, 0x75320);
FLY_VAR(Ptr<Motion>, shipMotion, 0x75378);
FLY_VAR(Ptr<Collider>, shipCollider, 0x7537c);
FLY_VAR(Ptr<Behaviour>, lastEnemy, 0x75380);  // the first mission is won when it is gone
FLY_VAR(Ptr<Script>, waves, 0x75384);
FLY_VAR(Ptr<Object>, target, 0x75388);  // what the enemies aim at
FLY_VAR(u32, frameCount, 0x7538c);
FLY_VAR(u8, shipDestroyed, 0x75abc);
FLY_VAR(u8, canyonLeft, 0x75abd);  // the ship is at the canyon's end
FLY_VAR(u8, muteExplosion, 0x76b54);  // the next one
FLY_VAR(i32, hitDifficulty, 0x76a18);
FLY_VAR(Ptr<OverlayEntry>, hudObjects, 0x76a50);
FLY_VAR(Ptr<Behaviour>, canyonCamera, 0xbfd44);
FLY_VAR(Picture, starPicture, 0xbfd3c);
FLY_VAR(Backdrop, canyonBackdrop, 0x79b04);
FLY_VAR(Asset, asteroidAssets, 0x75b9c);
FLY_VAR(Asset, canyonAssets, 0x7ad4a);
FLY_VAR(u32, waveScript, 0x78e90);

FLY_VAR(u32, frameStart, 0xc0dbc);
FLY_VAR(u32, clockNow, 0xc0dc0);
FLY_VAR(Ptr<u8>, drawTarget, 0xbe64c);
FLY_VAR(Ptr<u8>, shownPicture, 0xbe668);

FLY_VAR(SpriteDef, shipSprite, 0xb1850);
FLY_VAR(SpriteDef, laserSprite, 0xb1974);
FLY_VAR(SpriteDef, shieldSprite, 0x878b0);
FLY_VAR(Face, sparkFace, 0xb1f4c);

FLY_VAR(Ptr<i16>, sineTable, 0xbfd50);        // a quarter turn in 8192 steps
FLY_VAR(Ptr<i16>, arcSineTable, 0xbfd48);     // of -1 to 1 in 256 steps
FLY_VAR(Ptr<i16>, arcTangentTable, 0xbfd4c);  // of 0 to 1 in 512 steps
FLY_VAR(double, halfPi, 0x7158c);             // both to eleven places only
FLY_VAR(double, pi, 0x715b4);

struct Colour {
    u8 red, green, blue;
};
using Palette = Colour[256];
FLY_VAR(Palette, outerPalette, 0xc03a4);  // of the rest of the game
FLY_VAR(Palette, missionPalette, 0xc06a4);
FLY_VAR(Ptr<u8>, colourTable, 0xe1e88);  // 5:5:5 to a palette index

using Noise = i32[256];
FLY_VAR(Noise, noiseNumbers, 0xc09a4);


u32 arenaMark;  // how full the scratch arena was before the mission

u8* bytesOf(Palette& palette) { return &palette[0].red; }

// The two missions have a set of pictures each for the same sprites; the file names differ in the last digit.
void useSpritesOf(i32 mission) {
    for (SpriteDef* def : {&shipSprite, &shieldSprite, &explosionSprite, &laserSprite}) {
        char* name = def->file;
        name[strlen(name) - 1] = char('1' + mission);
    }
}

// Loading takes the number of the texture page, 256 rows each, out of the rows given here. The game sets them again
// afterwards, which puts it back.
void setSparkTexture(i32 left, i32 top, i32 right, i32 bottom) {
    const i32 uv[8] = {left, top, right, top, right, bottom, left, bottom};
    memcpy(sparkFace.uv, uv, sizeof uv);
}

void takePlayer() {
    player = static_cast<Behaviour*>(makePlayer());
    ship = player->object;
    shipMotion = ship->motion;
    shipCollider = ship->colliders;
    target = ship;
    shipDestroyed = 0;
}

void moveObjects() {
    runAllBehaviours();  // behaviours
    moveEverything();  // motion
    if (stage != 3) findHits();  // collisions
}

// Adds a list of objects and what hangs on them to the visible ones, sorted by distance.
void collectVisible(Object* list) { sightObjects(list); }

void startShapes() { clearDisplayList(); }
void drawShapes() {
    endDisplayList();
    drawDisplayList();
}

bool missionOver() {
    if (player && (player->flags & 1)) return true;
    if (canyonLeft) return true;
    return stage == Asteroids && lastEnemy && (lastEnemy->flags & 1);
}

u8* loadSound(const char* name) {
    File file = readFile(0x13, name);
    if (!file.size) return nullptr;
    u8* voc = static_cast<u8*>(allocate(file.size));
    memcpy(voc, file.data, file.size);
    return voc;
}

i16 toFixed(double x) { return i16(i32(x)); }

}  // namespace

// ---- A mission ----

bool prepareMission() {
    makeNoise();
    assetOwner = 0;
    return true;
}

void missionLeft() {}

bool setUpMission() {
    setUpFaces();                 // the lists of shapes to draw
    setIdentity(&cameraMatrix);  // no turn
    now = 0;
    hitDifficulty = difficulty;
    forgetObjects();  // objects
    resetColliders();  // colliders
    resetMotions();
    removeAllBehaviours();  // behaviours
    forgetCycles();
    resetOverlay();  // hudObjects
    resetWaypoints();
    cameraLevel = 0;
    muteExplosion = 0;
    canyonLeft = 0;

    switch (stage) {
        case Asteroids:
            scenery->flags |= 1;
            call(scenery->start);
            loadAsteroids();
            startLight(0);
            takePlayer();
            addSaturn();
            addFarPlanet();
            showShield(static_cast<Player*>(player.get()));  // health display
            followWithCamera(player, address::followInSpace);
            cameraLevel = 1;
            setScriptGlobals();
            waves = startScript(nullptr, &waveScript);
            lastEnemy = nullptr;
            break;
        case Canyon:
            scenery->flags &= ~1u;
            loadCanyon();
            resetCanyonObjects();
            startLight(1);
            preparePlanes();
            takePlayer();
            showShield(static_cast<Player*>(player.get()));  // health display
            canyonCamera = static_cast<Behaviour*>(followWithCamera(player, address::followInCanyon));
            enterCanyon(canyonStart, true, target, &cameraObject);
            // The drone that flies ahead.
            makeDrone(static_cast<Player*>(player.get())->track, player);
            resetSpawns();
            canyonReady();
            waves = nullptr;
            break;
        case 3:
            return false;
    }
    return true;
}

bool tearDownMission() {
    removeAllBehaviours();
    if (stage == Asteroids) freeAssets(assetOwner, &asteroidAssets);
    if (stage == Canyon) freeAssets(assetOwner, &canyonAssets);
    return true;
}

bool canyonReady() { return true; }

bool loadAsteroids() {
    loadPicture(&starPicture, "STARS.BKL");
    useSpritesOf(Asteroids);
    setSparkTexture(0x80, 0x18, 0x83, 0x1f);
    loadAssets(assetOwner, &asteroidAssets);
    assetsComplete(assetOwner, &asteroidAssets);
    setSparkTexture(0x80, 0x18, 0x83, 0x1f);
    return true;
}

bool loadCanyon() {
    loadBackdrop(&canyonBackdrop);
    useSpritesOf(Canyon);
    setSparkTexture(0x60, 0x1c0, 0x61, 0x1c7);
    loadAssets(assetOwner, &canyonAssets);
    assetsComplete(assetOwner, &canyonAssets);
    setSparkTexture(0x60, 0x1c0, 0x61, 0x1c7);
    return true;
}

bool beginMission(i32 mission) {
    stage = mission;
    stageCopy = mission;
    prepareMission();
    loadColours(mission);
    makeAngleTables();
    if (!setUpMission()) return false;

    arenaMark = scratchMark();
    drawTarget = backbuffer;
    placeMouse(160, 100);  // mouse to the middle
    loadSounds();
    setTimerRate(30);
    frameStart = readClock();
    clockNow = frameStart + FirstFrame;
    frameTime = FirstFrame;
    now = 0x147;
    playCd(mission + 1, 2);  // music
    readInput(&controlBits);
    return true;
}

bool missionFrame() {
    playEffect(5);  // the engine
    if (missionOver()) return false;

    frameCount++;
    if (stage != 3) memset(backbuffer, 0, ScreenBytes);
    readInput(&controlBits);
    moveObjects();

    startShapes();
    if (stage == Asteroids) {
        showPicture(&starPicture, 0, 0, backbuffer);
        drawShapes();
        startShapes();
    } else if (stage == Canyon)
        drawPanorama(reinterpret_cast<Panorama*>(&canyonBackdrop));

    startDrawLists();  // empties the display list
    if (scenery->flags & 1) call(scenery->step);
    forgetSightings();  // empties the list of visible objects
    if (stage == Canyon) {
        showCanyon(static_cast<Camera*>(canyonCamera.get())->track);
        collectVisible(canyonObjects);
    }
    collectVisible(as<Object>(objects));
    scenery->view->farthest = 128000;
    collectVisible(as<Object>(farObjects));
    scenery->view->farthest = 92160;
    drawSightings();  // each visible object makes its faces
    drawOverlay(hudObjects);
    drawFrame();  // draws them all
    drawShapes();
    showFrame(backbuffer, shownPicture);

    clockNow = readClock();
    waitForFrame(0xb40000 / (clockNow - frameStart));
    clockNow = readClock();
    i32 time = (clockNow - frameStart) / ClockPerTime;
    if (time < LongestFrame) frameTime = time;  // after a longer one, time goes on as before
    now += frameTime;
    frameStart = readClock();
    return true;
}

bool endMission() {
    stopCd();  // music
    stopSounds();  // sounds
    tearDownMission();
    memset(backbuffer, 0, ScreenBytes);
    freeAngleTables();
    missionLeft();
    restoreColours();
    release(starPicture.pixels);  // the second mission has no stars and frees those of the first once more
    freeSounds();
    releaseScratch(arenaMark);
    setTimerRate(15);
    return !(player->flags & 1);
}

// ---- Tables ----

// All values are cut, not rounded, to 16 bits with 1 = 32768 or half a turn = 32768.
void makeAngleTables() {
    constexpr i32 Sines = 8192, ArcSines = 257, ArcTangents = 512;
    sineTable = static_cast<i16*>(allocateClear(Sines * sizeof(i16)));
    for (i32 i = 0; i < Sines; i++) sineTable[i] = toFixed(std::sin(i * halfPi / Sines) * 32768);

    arcSineTable = static_cast<i16*>(allocateClear(ArcSines * sizeof(i16)));
    for (i32 i = 0; i < ArcSines; i++) arcSineTable[i] = toFixed(std::asin(i / 128.0 - 1) / pi * 32768);

    arcTangentTable = static_cast<i16*>(allocateClear(ArcTangents * sizeof(i16)));
    for (i32 i = 0; i < ArcTangents; i++) arcTangentTable[i] = toFixed(std::atan(i / 512.0) / pi * 32768);
}

void freeAngleTables() {
    release(sineTable);
    release(arcSineTable);
    release(arcTangentTable);
}

void makeNoise() {
    seedRandom(0);
    for (i32& value : noiseNumbers) value = random() & 0xfff;
}

// ---- Colours ----

void loadColours(i32 mission) {
    char name[16];
    snprintf(name, sizeof name, "LEVEL%d.PAL", mission + 1);
    File file = readFile(8, name);
    memcpy(missionPalette, file.data, file.size < sizeof missionPalette ? file.size : sizeof missionPalette);
    missionPalette[0] = {0, 0, 0};
    usePalette(bytesOf(missionPalette));

    constexpr u32 TableBytes = 0x8000;
    snprintf(name, sizeof name, "LEVEL%d.COL", mission + 1);
    file = readFile(8, name);
    if (file.size) {
        colourTable = static_cast<u8*>(allocate(TableBytes));
        memcpy(colourTable, file.data, file.size < TableBytes ? file.size : TableBytes);
    } else
        colourTable = nullptr;

    readPalette(bytesOf(outerPalette));
    fadeOut(bytesOf(outerPalette));
    memset(shownPicture, 0, ScreenBytes);
    setPalette(bytesOf(missionPalette));
}

void restoreColours() {
    fadeOut(bytesOf(missionPalette));
    memset(shownPicture, 0, ScreenBytes);
    release(colourTable);
    setPalette(bytesOf(outerPalette));
}

// ---- Sounds ----

void loadSounds() {
    explosionSound = loadSound("EXP1.VOC");
    bigExplosionSound = loadSound("EXP2.VOC");
    smallExplosionSound = loadSound("EXP0.VOC");
    laserSound = loadSound("LSR_SLF.VOC");
    enemyLaserSound = loadSound("LSR_NME.VOC");
    engineSound = loadSound("SHIP.VOC");
}

void freeSounds() {
    for (u8* voc : {explosionSound.get(), bigExplosionSound.get(), smallExplosionSound.get(), laserSound.get(),
                    enemyLaserSound.get(), engineSound.get()})
        release(voc);
    stopSounds();  // stops the sounds
}

}  // namespace fly
