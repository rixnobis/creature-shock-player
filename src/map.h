// The map the original did not have. Two of them: a sheet of paper to draw on while playing, and the answer
// sheet, worked out from the level files by tools/maps.py.
#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <vector>

struct MapPlace {
    int sheet;
    float x, y;  // east and south, a walk being about 1
    int marks;
};
struct MapLink {
    enum Kind { Walk, WalkOneWay, Film, FilmOneWay };
    int a, b;
    Kind kind;
};
struct MapDoor {
    int place, number;
    bool leads;  // or only comes out here
};
struct MapNode {
    uint32_t node;
    int place;
};

class LevelMap {
  public:
    enum Mode { Off, Paper, Answers };

    // `folder` is where the drawings are kept, one file for each sheet.
    void setFolder(const std::string& folder) { folder_ = folder; }
    void enter(int level);        // starts a new walk through that level
    void visit(uint32_t node);    // the player is there now
    void draw(Mode mode, int facing);  // into the current ImGui window
    static int placeOf(int level, uint32_t node);  // -1 when it is not on the map

  private:
    struct Stroke {
        std::vector<float> xy;  // 0 to 1 on the sheet
    };
    std::string folder_;
    int level_ = 0, place_ = -1, page_ = 1;
    std::set<int> seen_;

    std::vector<Stroke> strokes_;
    enum { Nothing, Drawing, Erasing } hand_ = Nothing;  // while the button is down
    bool eraser_ = false, clearing_ = false;

    int sheet_ = 0;
    float zoom_ = 1, panX_ = 0, panY_ = 0;
    bool onlySeen_ = false, follow_ = true;

    void drawPaper(int facing);
    void drawAnswers(int facing);
    void load();
    void save() const;
    std::string file() const {
        return folder_ + "map" + std::to_string(level_) + "-" + std::to_string(page_) + ".txt";
    }
};
