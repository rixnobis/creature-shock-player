#pragma once
#include <cstdint>
#include <string>

// Interactive QTE walk: open LEVELn.DAT + the level graph, start at `startNode`
// (byte offset into the .B32), and walk it - play each node's segment, run the
// free-crosshair / LMB-fire / RMB-shield loop during playback, branch on a zone
// hit vs. take the default-next otherwise. Returns 0 on clean exit.
int runInteractive(const std::string& datPath, const std::string& b32Path,
                   const std::string& posPath, uint32_t startNode);
