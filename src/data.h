// Finds and reads the game's files: a plain folder, a folder of copied discs, or disc images.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using Bytes = std::vector<uint8_t>;

// A readable file on disk or inside a disc image.
class DataFile {
  public:
    virtual ~DataFile() = default;
    virtual uint32_t size() const = 0;
    virtual uint32_t read(uint32_t offset, void* out, uint32_t n) = 0;  // returns the bytes read
};

class GameData {
  public:
    GameData();
    ~GameData();
    GameData(const GameData&) = delete;
    GameData& operator=(const GameData&) = delete;

    // `path` is a folder or a disc image (.iso, .bin, .cue). A folder may hold the game's files directly,
    // hold CRSHOCK folders, or hold the disc images. Can be called more than once.
    bool addRoot(const std::string& path);
    bool any() const { return !sources_.empty(); }

    // Names are relative to the CRSHOCK folder ("SPR/PANEL.SPR") and not case sensitive.
    std::unique_ptr<DataFile> open(const std::string& name) const;
    bool exists(const std::string& name) const;
    bool load(const std::string& name, Bytes& out) const;

    // SHOCK.EXE, which sits beside the CRSHOCK folder on disc 1 and in the installed game.
    bool loadProgram(Bytes& out) const;

    // Audio track of a disc image: 16-bit stereo at 44100 Hz. Empty when there is no image.
    bool loadCdTrack(int disc, int track, std::vector<int16_t>& out) const;

    std::string describe() const;

  private:
    struct Source;
    std::vector<std::unique_ptr<Source>> sources_;
    void addFolder(const std::string& path, int depth);
    bool addImage(const std::string& path);
};
