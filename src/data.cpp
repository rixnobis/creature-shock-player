#include "data.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace {

std::string upper(std::string s) {
    for (char& c : s) c = c == '\\' ? '/' : (char)std::toupper((unsigned char)c);
    return s;
}

class DiskFile : public DataFile {
  public:
    explicit DiskFile(const fs::path& p) : f_(p, std::ios::binary) {
        if (!f_) return;
        f_.seekg(0, std::ios::end);
        size_ = (uint32_t)f_.tellg();
    }
    bool ok() const { return (bool)f_; }
    uint32_t size() const override { return size_; }
    uint32_t read(uint32_t offset, void* out, uint32_t n) override {
        f_.clear();
        f_.seekg(offset);
        f_.read((char*)out, n);
        return (uint32_t)f_.gcount();
    }

  private:
    std::ifstream f_;
    uint32_t size_ = 0;
};

// ISO 9660 on a data track of 2048 or 2352 byte sectors.
class Image {
  public:
    struct Extent {
        uint32_t lba, size;
    };
    struct Track {
        int number;
        bool audio;
        uint32_t start;  // sector in its file
        fs::path file;
    };

    bool open(const fs::path& p) {
        f_ = std::make_unique<DiskFile>(p);
        if (!f_->ok()) return false;
        for (auto [ss, off] : {std::pair<uint32_t, uint32_t>{2048, 0}, {2352, 16}, {2352, 24}}) {
            sector_ = ss;
            dataOffset_ = off;
            uint8_t pvd[2048];
            if (!readSector(16, pvd) || pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0) continue;
            walk(le32(pvd + 156 + 2), le32(pvd + 156 + 10), "", 0);
            return !files_.empty();
        }
        return false;
    }

    std::map<std::string, Extent> files_;
    std::vector<Track> tracks_;

    uint32_t readFile(const Extent& e, uint32_t offset, void* out, uint32_t n) {
        if (offset >= e.size) return 0;
        n = std::min(n, e.size - offset);
        uint32_t done = 0;
        uint8_t buf[2048];
        while (done < n) {
            uint32_t at = offset + done, in = at % 2048, take = std::min(2048 - in, n - done);
            if (!readSector(e.lba + at / 2048, buf)) break;
            std::memcpy((uint8_t*)out + done, buf + in, take);
            done += take;
        }
        return done;
    }

    bool readAudio(int number, std::vector<int16_t>& out) {
        if (sector_ != 2352) return false;
        for (size_t i = 0; i < tracks_.size(); i++) {
            if (tracks_[i].number != number || !tracks_[i].audio) continue;
            const Track& t = tracks_[i];
            DiskFile f(t.file);
            bool last = i + 1 == tracks_.size() || tracks_[i + 1].file != t.file;
            uint32_t end = last ? f.size() / 2352 : tracks_[i + 1].start;
            if (end <= t.start) return false;
            uint32_t bytes = (end - t.start) * 2352;
            out.resize(bytes / 2);
            return f.read(t.start * 2352, out.data(), bytes) == bytes;
        }
        return false;
    }

  private:
    static uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
    bool readSector(uint32_t lba, uint8_t* out) {
        return f_->read(lba * sector_ + dataOffset_, out, 2048) == 2048;
    }
    void walk(uint32_t lba, uint32_t size, const std::string& prefix, int depth) {
        if (depth > 8) return;
        uint8_t s[2048];
        for (uint32_t done = 0; done < size; done += 2048, lba++) {
            if (!readSector(lba, s)) return;
            for (uint32_t o = 0; o + 33 < 2048 && s[o] != 0; o += s[o]) {
                uint32_t len = s[o + 32];
                if (o + 33 + len > 2048) break;
                if (len == 1 && s[o + 33] < 2) continue;  // "." and ".."
                std::string name((const char*)s + o + 33, len);
                if (size_t semi = name.find(';'); semi != std::string::npos) name.resize(semi);
                name = prefix + upper(name);
                Extent e{le32(s + o + 2), le32(s + o + 10)};
                if (s[o + 25] & 2)
                    walk(e.lba, e.size, name + "/", depth + 1);
                else
                    files_[name] = e;
            }
        }
    }

    std::unique_ptr<DiskFile> f_;
    uint32_t sector_ = 2048, dataOffset_ = 0;
};

class ImageFile : public DataFile {
  public:
    ImageFile(std::shared_ptr<Image> img, Image::Extent e) : img_(std::move(img)), e_(e) {}
    uint32_t size() const override { return e_.size; }
    uint32_t read(uint32_t offset, void* out, uint32_t n) override { return img_->readFile(e_, offset, out, n); }

  private:
    std::shared_ptr<Image> img_;
    Image::Extent e_;
};

// A cue sheet may have one file for the whole disc or one for each track.
struct CueSheet {
    fs::path file;  // the one with the data track
    std::vector<Image::Track> tracks;
};

bool readCue(const fs::path& path, CueSheet& out) {
    std::ifstream f(path);
    std::string line;
    fs::path file;
    while (std::getline(f, line)) {
        std::istringstream is(line);
        std::string word;
        is >> word;
        word = upper(word);
        if (word == "FILE") {
            size_t a = line.find('"'), b = line.rfind('"');
            if (a != std::string::npos && b > a)
                word = line.substr(a + 1, b - a - 1);
            else
                is >> word;
            file = path.parent_path() / word;
        } else if (word == "TRACK") {
            int n = 0;
            std::string type;
            is >> n >> type;
            bool audio = upper(type) == "AUDIO";
            out.tracks.push_back({n, audio, 0, file});
            if (!audio && out.file.empty()) out.file = file;
        } else if (word == "INDEX" && !out.tracks.empty()) {
            int n = 0, m = 0, s = 0, fr = 0;
            char c;
            is >> n >> m >> c >> s >> c >> fr;
            if (n == 1) out.tracks.back().start = (uint32_t)((m * 60 + s) * 75 + fr);
        }
    }
    return !out.file.empty();
}

}  // namespace

struct GameData::Source {
    std::string name;
    fs::path folder;                            // the CRSHOCK folder, or
    std::shared_ptr<Image> image;               // a disc image
    std::map<std::string, fs::path> files;      // folder contents, upper-case keys
    fs::path program;
};

GameData::GameData() = default;
GameData::~GameData() = default;

void GameData::addFolder(const std::string& path, int depth) {
    std::error_code ec;
    fs::path dir(path);
    fs::path program;
    std::vector<fs::path> subdirs, images;
    bool isGame = false;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        std::string n = upper(e.path().filename().string());
        if (e.is_directory(ec)) {
            subdirs.push_back(e.path());
            if (n == "INTRO" || n == "SPR" || n == "BRIEF") isGame = true;
        } else {
            if (n == "SHOCK.EXE") program = e.path();
            std::string ext = upper(e.path().extension().string());
            if (ext == ".CUE" || ext == ".ISO" || ext == ".BIN") images.push_back(e.path());
        }
    }
    if (isGame || !program.empty()) {
        auto s = std::make_unique<Source>();
        s->name = dir.string();
        s->folder = dir;
        s->program = program;
        if (isGame)
            for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator();
                 it.increment(ec))
                if (it->is_regular_file(ec))
                    s->files[upper(fs::relative(it->path(), dir, ec).generic_string())] = it->path();
        sources_.push_back(std::move(s));
        if (isGame) return;
    }
    // Cue sheets first: they name their image and its audio tracks.
    std::sort(images.begin(), images.end(), [](const fs::path& a, const fs::path& b) {
        auto key = [](const fs::path& p) {
            return std::make_pair(upper(p.extension().string()) == ".CUE" ? 0 : 1, p.filename().string());
        };
        return key(a) < key(b);
    });
    std::vector<fs::path> used;
    for (auto& p : images) {
        if (std::find(used.begin(), used.end(), p.filename()) != used.end()) continue;
        CueSheet cue;
        if (upper(p.extension().string()) == ".CUE" && readCue(p, cue))
            for (const Image::Track& t : cue.tracks) used.push_back(t.file.filename());
        addImage(p.string());
    }
    if (depth < 2) {
        std::sort(subdirs.begin(), subdirs.end());
        for (auto& d : subdirs) addFolder(d.string(), depth + 1);
    }
}

bool GameData::addImage(const std::string& path) {
    auto img = std::make_shared<Image>();
    CueSheet cue;
    fs::path file(path);
    if (upper(file.extension().string()) == ".CUE") {
        if (!readCue(file, cue)) return false;
        file = cue.file;
    }
    if (!img->open(file)) return false;
    img->tracks_ = cue.tracks;
    bool game = false;
    for (auto& [n, e] : img->files_) game |= n.rfind("CRSHOCK/", 0) == 0;
    if (!game) return false;
    auto s = std::make_unique<Source>();
    s->name = path;
    s->image = img;
    sources_.push_back(std::move(s));
    return true;
}

bool GameData::addRoot(const std::string& path) {
    std::error_code ec;
    size_t before = sources_.size();
    if (fs::is_directory(path, ec))
        addFolder(path, 0);
    else
        addImage(path);
    return sources_.size() > before;
}

std::unique_ptr<DataFile> GameData::open(const std::string& name) const {
    std::string key = upper(name);
    for (auto& s : sources_) {
        if (s->image) {
            auto it = s->image->files_.find("CRSHOCK/" + key);
            if (it != s->image->files_.end()) return std::make_unique<ImageFile>(s->image, it->second);
        } else {
            auto it = s->files.find(key);
            if (it == s->files.end()) continue;
            auto f = std::make_unique<DiskFile>(it->second);
            if (f->ok()) return f;
        }
    }
    return nullptr;
}

bool GameData::exists(const std::string& name) const { return open(name) != nullptr; }

bool GameData::load(const std::string& name, Bytes& out) const {
    auto f = open(name);
    if (!f) return false;
    out.resize(f->size());
    return f->read(0, out.data(), f->size()) == f->size();
}

bool GameData::loadProgram(Bytes& out) const {
    for (auto& s : sources_) {
        std::unique_ptr<DataFile> f;
        if (s->image) {
            auto it = s->image->files_.find("SHOCK.EXE");
            if (it != s->image->files_.end()) f = std::make_unique<ImageFile>(s->image, it->second);
        } else {
            fs::path p = s->program;
            std::error_code ec;
            if (p.empty())  // the folder above CRSHOCK, as on the disc
                for (auto& e : fs::directory_iterator(fs::absolute(s->folder, ec).parent_path(), ec))
                    if (upper(e.path().filename().string()) == "SHOCK.EXE") p = e.path();
            if (!p.empty()) f = std::make_unique<DiskFile>(p);
        }
        if (!f || f->size() == 0) continue;
        out.resize(f->size());
        if (f->read(0, out.data(), f->size()) == f->size()) return true;
    }
    return false;
}

bool GameData::loadCdTrack(int disc, int track, std::vector<int16_t>& out) const {
    // A disc is known by its level: LEVEL1.DAT is on disc 1, LEVEL2.DAT on disc 2.
    std::string mark = disc == 2 ? "CRSHOCK/LEVEL2.DAT" : "CRSHOCK/LEVEL1.DAT";
    for (auto& s : sources_)
        if (s->image && s->image->files_.count(mark) && s->image->readAudio(track, out)) return true;
    return false;
}

std::string GameData::describe() const {
    std::string out;
    for (auto& s : sources_) {
        if (!out.empty()) out += "\n";
        out += s->name;
    }
    return out;
}
