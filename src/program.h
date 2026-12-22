// The user's own SHOCK.EXE, laid out in memory as DOS/4GW loads it. Some of the game's texts and tables only
// exist in there: the credits, the scripts of the briefings, the waves of the light-gun scenes.
#pragma once
#include <string>

#include "data.h"

class Program {
  public:
    bool load(const GameData& d);  // false when it is missing or another version
    bool ok() const { return ok_; }
    const Bytes& image() const { return mem_; }  // from address 0
    int32_t at(uint32_t address, int index = 0) const;  // a 32-bit value
    std::string text(uint32_t address) const;

  private:
    Bytes mem_;
    bool ok_ = false;
};
