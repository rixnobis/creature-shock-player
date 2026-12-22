#include "machine.h"

#include <algorithm>

#include "functions.h"

namespace fly {

namespace {
Machine* machine = nullptr;
u8 shown[768];
i32 mouseX = 160, mouseY = 100;
constexpr u32 ClockRate = 1193180;  // of the timer of a PC
u32 clock = ClockRate;

// A store for what lives as long as the mission. Its records are given back all at once.
FLY_VAR(u32, scratchSize, 0x7492c);
FLY_VAR(u32, scratchStart, 0x74930);
FLY_VAR(u32, scratchTop, 0x74934);

FLY_VAR(Ptr<u8>, drawTarget, 0xbe64c);
FLY_VAR(Ptr<u8>, videoMemory, 0xbe668);
FLY_VAR(i32, mousePresent, 0xbe670);
FLY_VAR(i32, soundOn, 0x74378);
FLY_VAR(i32, flying, 0xbc8f4);

constexpr u32 ScratchSize = 0x30000;
}  // namespace

void boot(const u8* image, u32 size, Machine* m) {
    machine = m;
    memset(mem, 0, MemSize);
    memcpy(mem + 0x10000, image + 0x10000, std::min(size, HeapStart) - 0x10000);
    theHeap() = {};
    backbuffer = drawTarget = static_cast<u8*>(allocateClear(320 * 200 + 1024));
    videoMemory = static_cast<u8*>(allocateClear(320 * 200 + 1024));
    scratchStart = scratchTop = addressOf(allocateClear(ScratchSize));
    scratchSize = ScratchSize;
    mousePresent = soundOn = flying = 1;
    memset(shown, 0, sizeof shown);
}

File readFile(int directory, const char* name) { return machine->file(directory, name); }
void playSound(const u8* voc, int priority) { machine->sound(voc, priority, false); }
void loopSound(const u8* voc, int priority) { machine->sound(voc, priority, true); }
void stopSounds() { machine->stopSounds(); }
void playCd(i32 disc, i32 track) { machine->cd(disc, track); }
void stopCd() { machine->cd(0, 0); }

// The game puts the pointer back in the middle after each look, and steers by where it finds it.
i32 readMouse(i32* x, i32* y) {
    int dx = 0, dy = 0;
    u32 buttons = machine->mouse(dx, dy);
    *x = std::clamp(mouseX + dx, 0, 319);
    *y = std::clamp(mouseY + dy, 0, 199);
    return i32(buttons);
}
void placeMouse(i32 x, i32 y) {
    mouseX = x;
    mouseY = y;
}

// The missions measure how long a frame takes, and move everything by that. Here a frame always takes 1/30 s: the
// player waits for the time to show it.
void setTimerRate(i32) {}
u32 readClock() { return clock; }
void waitForFrame(i32) {}
void showFrame(const u8*, u8*) { clock += ClockRate / 30; }

// 0x13845. The first row and column are left out.
void plot(i32 x, i32 y, u8 colour) {
    if (x > 0 && x < 320 && y > 0 && y < 200) drawTarget[x + y * 320] = colour;
}

void readPalette(u8* rgb) { memcpy(rgb, shown, sizeof shown); }
void setPalette(const u8* rgb) {
    memcpy(shown, rgb, sizeof shown);
    machine->palette(shown);
}
void fadeOut(const u8* rgb) {
    machine->fadeOut(rgb);
    memset(shown, 0, sizeof shown);
}

u8* takeScratch(u32 bytes) {
    if (scratchTop + bytes > scratchStart + scratchSize) return nullptr;
    u8* p = mem + scratchTop;
    scratchTop += bytes;
    return p;
}
u32 scratchMark() { return scratchTop; }
void releaseScratch(u32 mark) { scratchTop = mark; }

}  // namespace fly
