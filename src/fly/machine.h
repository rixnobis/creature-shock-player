// What the flying missions need of the world outside their memory. The player supplies one, and so can a test.
#pragma once
#include "mem.h"

namespace fly {

class Machine {
  public:
    virtual ~Machine() = default;
    virtual File file(int directory, const char* name) = 0;  // 8: FLY, 0x13: VOC
    virtual void sound(const u8* voc, int priority, bool loop) = 0;
    virtual void stopSounds() = 0;
    virtual void cd(int disc, int track) = 0;  // disc 0: silence
    virtual u32 mouse(int& x, int& y) = 0;     // movement since the last look, buttons: 1 left, 2 right
    virtual void readPalette(u8* rgb) = 0;  // the one that is on the screen
    virtual void palette(const u8* rgb) = 0;
    virtual void fadeOut(const u8* rgb) = 0;
};

// Loads the program's image and starts over with an empty heap.
void boot(const u8* image, u32 size, Machine* machine);

}  // namespace fly
