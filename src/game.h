#pragma once
#include <cstdint>
#include <string>

class App;

// The three per-level files, derived from the game-data dir + a level number
// (1..3): <dir>/LEVELn.DAT, <dir>/BIN/_LEVn.B32, <dir>/LEVELn.POS. One helper so
// the CLI and the Launch menu resolve paths the same way.
struct LevelPaths {
    std::string dat, b32, pos;
};
LevelPaths levelPaths(const std::string& gamedir, int level);

// Immediate modes. Each borrows an already-initialised App (window + ImGui) so
// the launcher and the command line share one window. Returns a process exit
// code (0 = clean / completed, non-zero = load failure).
int runPlaythrough(App& app, const std::string& gamedir);
int runInteractive(App& app, const std::string& gamedir, int level, uint32_t startNode);
int runSegment(App& app, const std::string& gamedir, int level, int segIdx);
int playStandaloneFile(App& app, const std::string& gamedir, const std::string& relPath);

// Menu-driven launcher (used when no action flag is given): shows a "Launch"
// menu whose items dispatch the modes above, returning here when each finishes.
int runShell(App& app, const std::string& gamedir);
