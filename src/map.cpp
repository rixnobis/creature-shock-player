#include "map.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <fstream>
#include <span>
#include <sstream>

#include "imgui.h"

namespace {

enum Marks { Fight = 1, Ammo = 2, Health = 4, Scene = 8, Exit = 16, Countdown = 32 };

#include "maps.inc"

struct LevelData {
    std::span<const MapPlace> places;
    std::span<const MapLink> links;
    std::span<const MapDoor> doors;
    std::span<const MapNode> nodes;
};

LevelData dataOf(int level) {
    if (level == 1) return {PLACES1, LINKS1, {}, NODES1};
    if (level == 2) return {PLACES2, LINKS2, DOORS2, NODES2};
    if (level == 3) return {PLACES3, LINKS3, {}, NODES3};
    return {};
}

constexpr const char* SHEETS2[] = {"Corridors", "Tubes", "One floor up"};

constexpr ImU32 PAPER = IM_COL32(250, 246, 232, 255), INK = IM_COL32(60, 50, 40, 255),
                EDGE = IM_COL32(120, 100, 80, 255), FLOOR = IM_COL32(230, 218, 190, 255),
                RED = IM_COL32(200, 40, 30, 255), BLUE = IM_COL32(60, 80, 160, 255),
                GREEN = IM_COL32(0, 130, 40, 255), PENCIL = IM_COL32(70, 70, 80, 255);
constexpr float ERASER = 9, STEP = 2;  // pixels
constexpr int PAGES = 4;

struct Mark {
    int bit;
    const char* text;
    ImU32 colour;
};
constexpr Mark MARKS[] = {{Fight, "fight", RED},
                          {Ammo, "ammunition", IM_COL32(30, 110, 200, 255)},
                          {Health, "health", GREEN},
                          {Scene, "shooting scene", IM_COL32(210, 110, 0, 255)},
                          {Countdown, "countdown", IM_COL32(140, 30, 160, 255)},
                          {Exit, "exit", IM_COL32(140, 30, 160, 255)}};

ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }
ImVec2 operator-(ImVec2 a, ImVec2 b) { return {a.x - b.x, a.y - b.y}; }
ImVec2 operator*(ImVec2 a, float k) { return {a.x * k, a.y * k}; }

ImVec2 heading(int facing) {
    float a = (float)facing * 3.14159265f / 8;
    return {std::sin(a), -std::cos(a)};
}

void arrow(ImDrawList* d, ImVec2 at, ImVec2 way, float size, ImU32 colour) {
    ImVec2 side = {-way.y, way.x};
    d->AddTriangleFilled(at + way * size, at - way * (size * 0.7f) + side * (size * 0.7f),
                         at - way * (size * 0.7f) - side * (size * 0.7f), colour);
}

// The compass, as on the panel: north is up, the needle is where the player looks.
void compass(ImDrawList* d, ImVec2 at, int facing) {
    d->AddCircle(at, 22, INK, 0, 1.5f);
    ImVec2 n = ImGui::CalcTextSize("N");
    d->AddText(at - ImVec2(n.x / 2, 24 + n.y), INK, "N");
    ImVec2 way = heading(facing);
    d->AddLine(at - way * 14, at + way * 12, RED, 2);
    arrow(d, at + way * 12, way, 6, RED);
}

}  // namespace

int LevelMap::placeOf(int level, uint32_t node) {
    auto nodes = dataOf(level).nodes;
    auto it = std::ranges::lower_bound(nodes, node, {}, &MapNode::node);
    return it != nodes.end() && it->node == node ? it->place : -1;
}

void LevelMap::enter(int level) {
    seen_.clear();
    place_ = -1;
    sheet_ = 0;
    if (level == level_) return;
    level_ = level;
    page_ = 1;
    zoom_ = 1;
    follow_ = true;
    load();
}

void LevelMap::visit(uint32_t node) {
    int p = placeOf(level_, node);
    if (p < 0) return;
    place_ = p;
    seen_.insert(p);
}

void LevelMap::load() {
    strokes_.clear();
    hand_ = Nothing;
    std::ifstream f(file());
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        Stroke s;
        float v;
        while (in >> v) s.xy.push_back(v);
        s.xy.resize(s.xy.size() & ~(size_t)1);
        if (!s.xy.empty()) strokes_.push_back(std::move(s));
    }
}

void LevelMap::save() const {
    if (folder_.empty()) return;
    std::ofstream f(file());
    for (const Stroke& s : strokes_) {
        for (float v : s.xy) f << v << ' ';
        f << '\n';
    }
}

void LevelMap::draw(Mode mode, int facing) {
    if (level_ == 0) {
        ImGui::TextUnformatted("The map of a level shows up once you are in it.");
        return;
    }
    if (mode == Paper)
        drawPaper(facing);
    else
        drawAnswers(facing);
}

void LevelMap::drawPaper(int facing) {
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Level %d", level_);
    ImGui::SameLine();
    if (ImGui::RadioButton("Pencil", !eraser_)) eraser_ = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Eraser", eraser_)) eraser_ = true;
    ImGui::SameLine();
    // Asks once more: there is no way back.
    if (ImGui::Button(clearing_ ? "Really?###clear" : "Clear###clear")) {
        if (clearing_) {
            strokes_.clear();
            save();
        }
        clearing_ = !clearing_;
    } else if (clearing_ && ImGui::IsMouseClicked(0) && !ImGui::IsItemHovered()) {
        clearing_ = false;
    }
    for (int i = 1; i <= PAGES; i++) {
        ImGui::SameLine(0, i == 1 ? 24.0f : 2.0f);
        bool here = i == page_;
        if (here) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button((" " + std::to_string(i) + " ").c_str()) && !here) {
            page_ = i;
            load();
        }
        if (here) ImGui::PopStyleColor();
    }

    // As large as fits, always in the same shape, so that a drawing keeps its own.
    constexpr float SHAPE = 1.1f;
    ImVec2 room = ImGui::GetContentRegionAvail(), at = ImGui::GetCursorScreenPos();
    float w = std::max(50.0f, std::min(room.x, room.y / SHAPE)), h = w * SHAPE;
    ImGui::InvisibleButton("sheet", {w, h});
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, at + ImVec2(w, h), PAPER);
    d->PushClipRect(at, at + ImVec2(w, h), true);

    ImVec2 mouse = ImGui::GetIO().MousePos, here = mouse - at;
    if (ImGui::IsItemActive()) {
        if (eraser_ || ImGui::GetIO().KeyShift) {
            // Cuts out the points it touches; what is left of a line becomes lines of its own.
            std::vector<Stroke> left;
            for (const Stroke& s : strokes_) {
                Stroke part;
                for (size_t i = 0; i < s.xy.size(); i += 2) {
                    float dx = s.xy[i] * w - here.x, dy = s.xy[i + 1] * h - here.y;
                    if (dx * dx + dy * dy > ERASER * ERASER) {
                        part.xy.insert(part.xy.end(), {s.xy[i], s.xy[i + 1]});
                    } else if (!part.xy.empty()) {
                        left.push_back(std::move(part));
                        part = {};
                    }
                }
                if (!part.xy.empty()) left.push_back(std::move(part));
            }
            strokes_ = std::move(left);
            hand_ = Erasing;
        } else {
            float x = std::clamp(here.x / w, 0.0f, 1.0f), y = std::clamp(here.y / h, 0.0f, 1.0f);
            if (hand_ != Drawing) strokes_.push_back({{x, y}});
            hand_ = Drawing;
            // Points close together, so that the eraser can cut anywhere.
            std::vector<float>& xy = strokes_.back().xy;
            float px = xy[xy.size() - 2], py = xy.back(), dx = (x - px) * w, dy = (y - py) * h;
            int n = (int)(std::sqrt(dx * dx + dy * dy) / STEP);
            for (int i = 1; i <= n; i++)
                xy.insert(xy.end(), {px + (x - px) * (float)i / (float)n, py + (y - py) * (float)i / (float)n});
        }
    } else if (hand_ != Nothing) {
        hand_ = Nothing;
        save();
    }

    std::vector<ImVec2> line;
    for (const Stroke& s : strokes_) {
        line.clear();
        for (size_t i = 0; i < s.xy.size(); i += 2) line.push_back(at + ImVec2(s.xy[i] * w, s.xy[i + 1] * h));
        if (line.size() == 1)
            d->AddCircleFilled(line[0], 1.5f, PENCIL);
        else
            d->AddPolyline(line.data(), (int)line.size(), PENCIL, 2);
    }
    compass(d, at + ImVec2(w - 34, 48), facing);
    if (eraser_ && ImGui::IsItemHovered()) d->AddCircle(mouse, ERASER, INK);
    d->PopClipRect();
}

void LevelMap::drawAnswers(int facing) {
    LevelData map = dataOf(level_);
    if (map.places.empty()) return;
    if (follow_ && place_ >= 0) sheet_ = map.places[(size_t)place_].sheet;
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Level %d", level_);
    if (level_ == 2) {
        for (int i = 0; i < 3; i++) {
            ImGui::SameLine();
            if (ImGui::RadioButton(SHEETS2[i], sheet_ == i)) {
                sheet_ = i;
                follow_ = false;
                zoom_ = 1;
            }
        }
    }
    ImGui::Checkbox("Only where I have been", &onlySeen_);
    ImGui::SameLine();
    ImGui::Checkbox("Follow me", &follow_);

    ImVec2 room = ImGui::GetContentRegionAvail(), at = ImGui::GetCursorScreenPos();
    room = {std::max(room.x, 50.0f), std::max(room.y, 50.0f)};
    ImGui::InvisibleButton("map", room);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, at + room, PAPER);

    ImVec2 low = {FLT_MAX, FLT_MAX}, high = {-FLT_MAX, -FLT_MAX};
    for (const MapPlace& p : map.places) {
        if (p.sheet != sheet_) continue;
        low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    // The whole sheet at zoom 1; the wheel zooms around the mouse, and the mouse drags.
    float whole = std::min((room.x - 60) / (high.x - low.x + 1), room.y / (high.y - low.y + 1.6f));
    ImVec2 mouse = ImGui::GetIO().MousePos, middle = at + ImVec2(room.x - 60, room.y) * 0.5f;  // words need the 60
    if (zoom_ == 1) panX_ = (low.x + high.x) / 2, panY_ = (low.y + high.y) / 2;
    if (float wheel = ImGui::GetIO().MouseWheel; wheel != 0 && ImGui::IsItemHovered()) {
        float before = whole * zoom_;
        zoom_ = std::clamp(zoom_ * std::pow(1.2f, wheel), 1.0f, 8.0f);
        float move = 1 / before - 1 / (whole * zoom_);
        panX_ += (mouse.x - middle.x) * move;
        panY_ += (mouse.y - middle.y) * move;
    }
    float scale = whole * zoom_;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0)) {
        follow_ = false;
        panX_ -= ImGui::GetIO().MouseDelta.x / scale;
        panY_ -= ImGui::GetIO().MouseDelta.y / scale;
    } else if (follow_ && zoom_ > 1 && place_ >= 0) {
        panX_ = map.places[(size_t)place_].x;
        panY_ = map.places[(size_t)place_].y;
    }
    auto spot = [&](int i) {
        const MapPlace& p = map.places[(size_t)i];
        return middle + ImVec2(p.x - panX_, p.y - panY_) * scale;
    };
    auto shown = [&](int i) { return map.places[(size_t)i].sheet == sheet_ && (!onlySeen_ || seen_.contains(i)); };

    d->PushClipRect(at, at + room, true);
    float wide = std::clamp(scale * 0.2f, 4.0f, 14.0f);
    for (int pass = 0; pass < 2; pass++)
        for (const MapLink& l : map.links)
            if (shown(l.a) && shown(l.b) && l.kind <= MapLink::WalkOneWay)
                d->AddLine(spot(l.a), spot(l.b), pass ? FLOOR : EDGE, pass ? wide - 2.5f : wide);
    for (const MapLink& l : map.links) {
        if (!shown(l.a) || !shown(l.b)) continue;
        ImVec2 a = spot(l.a), v = spot(l.b) - a;
        float n = std::sqrt(v.x * v.x + v.y * v.y);
        if (n < 1) continue;
        v = v * (1 / n);
        if (l.kind >= MapLink::Film)
            for (float k = 0; k < n; k += 10) d->AddLine(a + v * k, a + v * std::min(n, k + 5), BLUE, 2);
        if (l.kind == MapLink::WalkOneWay || l.kind == MapLink::FilmOneWay)
            arrow(d, a + v * (n * 0.6f), v, wide * 0.6f, l.kind == MapLink::WalkOneWay ? RED : BLUE);
    }
    float dot = std::clamp(scale * 0.05f, 1.5f, 4.0f);
    for (int i = 0; i < (int)map.places.size(); i++) {
        if (!shown(i)) continue;
        d->AddCircleFilled(spot(i), dot, INK);
        ImVec2 text = spot(i) + ImVec2(wide * 0.6f + 2, -ImGui::GetFontSize() / 2);
        for (const MapDoor& door : map.doors) {
            if (door.place != i) continue;
            std::string s = (door.leads ? "" : "from ") + std::to_string(door.number);
            ImVec2 size = ImGui::CalcTextSize(s.c_str());
            d->AddRectFilled(text - ImVec2(2, 0), text + size + ImVec2(2, 0), BLUE, 3);
            d->AddText(text, IM_COL32_WHITE, s.c_str());
            text.y += size.y + 1;
        }
        for (const Mark& m : MARKS) {
            if (!(map.places[(size_t)i].marks & m.bit)) continue;
            d->AddRectFilled(text, text + ImGui::CalcTextSize(m.text), PAPER & IM_COL32(255, 255, 255, 190), 2);
            d->AddText(text, m.colour, m.text);
            text.y += ImGui::GetFontSize();
        }
    }
    if (place_ >= 0 && map.places[(size_t)place_].sheet == sheet_) {
        d->AddCircleFilled(spot(place_), 11, IM_COL32(255, 255, 255, 200));
        d->AddCircle(spot(place_), 11, GREEN, 0, 2);
        arrow(d, spot(place_), heading(facing), 8, GREEN);
    }
    compass(d, at + ImVec2(room.x - 34, 48), facing);
    d->PopClipRect();
}
