// The two flying missions: 0 through space to the creature, 1 through a canyon.
#pragma once
#include "host.h"
#include "program.h"

bool flightAvailable(const Program& program, const GameData& data);
// True: the ship came through. Throws a std::runtime_error when a file is missing or damaged.
bool runFlight(Host& host, const Program& program, int stage, int difficulty);
// For a robot: flies the mission that is under way, false when there is none.
bool flightPilot(Mouse& mouse, bool unhurt);
