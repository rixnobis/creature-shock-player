// The light-gun scenes, op 0x305. The levels use 0-3 (level 1) and 5-8 (level 2).
#pragma once
#include "level.h"
#include "program.h"

void runShootStage(LevelRun& level, const Program& program, int stage);
