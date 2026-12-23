#include "saves.h"

#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

#include "artpack.h"

namespace fs = std::filesystem;

namespace rh {

namespace {
constexpr char META_MAGIC[4] = {'R', 'H', 'S', 'M'};
// Version 1: season was the CUBESn digit. Version 2: the timekeeper's season,
// plus year and day.
constexpr uint8_t META_VERSION = 2;

// The picture: this, a version, its size, the checksums of the save it was taken
// for and of the pixels, then the pixels, three bytes each.
constexpr char VIEW_MAGIC[4] = {'R', 'H', 'S', 'V'};
constexpr uint8_t VIEW_VERSION = 1;
constexpr size_t VIEW_PIXELS = size_t(PICTURE_W) * PICTURE_H;

uint32_t crc32(const uint8_t* p, size_t n) {
    static const std::vector<uint32_t> table = [] {
        std::vector<uint32_t> t(256);
        for (uint32_t i = 0; i < 256; ++i) {
            t[i] = i;
            for (int k = 0; k < 8; ++k) t[i] = t[i] >> 1 ^ (t[i] & 1 ? 0xEDB88320u : 0);
        }
        return t;
    }();
    uint32_t c = ~0u;
    for (; n > 0; --n) c = c >> 8 ^ table[(c ^ *p++) & 0xFF];
    return ~c;
}

int64_t fileTime(const fs::path& p) {
    std::error_code ec;
    const auto ft = fs::last_write_time(p, ec);
    if (ec) return 0;
    // file_clock -> system_clock, portable in C++17
    const auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count();
}

template <class T> void put(std::ostream& o, T v) { o.write(reinterpret_cast<const char*>(&v), sizeof v); }
template <class T> bool get(std::istream& i, T& v) { return bool(i.read(reinterpret_cast<char*>(&v), sizeof v)); }

// name: UTF-8, as all paths here. unwritten: set if there was no writing it, as without room;
// not if only another program holds the file it was to replace.
bool writeFile(const std::string& name, const void* data, size_t n, bool* unwritten = nullptr) {
    const fs::path p = fs::u8path(name), tmp = fs::u8path(name + ".tmp");
    std::error_code ec, ignored;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(static_cast<const char*>(data), std::streamsize(n));
        f.close();  // the last of it is only written here: a full disk may show no sooner
        if (!f) ec = std::make_error_code(std::errc::io_error);
        if (!f && unwritten) *unwritten = true;
    }
    if (!ec) fs::rename(tmp, p, ec);  // replaces in one step, so a crash never leaves half a save
    if (ec) fs::remove(tmp, ignored);
    return !ec;
}
}  // namespace

SaveStore::SaveStore(std::string dir) : dir_(std::move(dir)) {}

std::string SaveStore::path(int slot) const {
    std::string name = slot == QUICK ? "quick" : slot == AUTO ? "auto" : "slot" + std::to_string(slot - SLOT1 + 1);
    return (fs::u8path(dir_) / (name + ".sav")).u8string();
}

const char* SaveStore::label(int slot) {
    static const char* names[SLOT_COUNT] = {"Quicksave", "Autosave", "Slot 1", "Slot 2", "Slot 3", "Slot 4", "Slot 5"};
    return slot >= 0 && slot < SLOT_COUNT ? names[slot] : "";
}

SlotMeta SaveStore::meta(int slot) const {
    SlotMeta m;
    const fs::path p = fs::u8path(path(slot));
    std::error_code ec;
    if (!fs::exists(p, ec)) return m;
    m.used = true;
    m.damaged = fs::file_size(p, ec) != STATUS_SIZE || ec;
    m.savedAt = fileTime(p);
    std::ifstream f(fs::u8path(path(slot) + ".meta"), std::ios::binary);
    char magic[4];
    uint8_t version = 0;
    if (!f.read(magic, 4) || std::memcmp(magic, META_MAGIC, 4) != 0 || !get(f, version) || version < 1 ||
        version > META_VERSION)
        return m;
    int64_t at = 0;
    int32_t season = -1, year = 1, day = 0;
    uint16_t w = 0, h = 0;
    if (!get(f, at) || !get(f, season)) return m;
    if (version >= 2 && (!get(f, year) || !get(f, day))) return m;
    if (!get(f, w) || !get(f, h)) return m;
    if (version == 1 && season >= 0 && season < 4) {
        static const int kFromCubes[4] = {0, 3, 1, 2};  // CUBES0 Spring, 1 Winter, 2 Summer, 3 Autumn
        season = kFromCubes[season];
    }
    std::vector<uint8_t> thumb(size_t(w) * h);
    std::array<uint8_t, 768> pal{};
    if (!f.read(reinterpret_cast<char*>(thumb.data()), std::streamsize(thumb.size())) ||
        !f.read(reinterpret_cast<char*>(pal.data()), 768))
        return m;
    m.savedAt = at;
    m.season = season;
    m.year = year;
    m.day = day;
    m.thumbW = w;
    m.thumbH = h;
    m.thumb = std::move(thumb);
    m.pal = pal;
    return m;
}

bool SaveStore::write(int slot, const std::vector<uint8_t>& status, const SlotMeta& m) {
    if (slot < 0 || slot >= SLOT_COUNT || status.size() != STATUS_SIZE) return false;
    std::error_code ec;
    fs::create_directories(fs::u8path(dir_), ec);
    std::ostringstream o;
    o.write(META_MAGIC, 4);
    put(o, META_VERSION);
    put(o, int64_t(m.savedAt));
    put(o, int32_t(m.season));
    put(o, int32_t(m.year));
    put(o, int32_t(m.day));
    const bool hasThumb = m.thumb.size() == size_t(m.thumbW) * size_t(m.thumbH);
    put(o, uint16_t(hasThumb ? m.thumbW : 0));
    put(o, uint16_t(hasThumb ? m.thumbH : 0));
    if (hasThumb) o.write(reinterpret_cast<const char*>(m.thumb.data()), std::streamsize(m.thumb.size()));
    o.write(reinterpret_cast<const char*>(m.pal.data()), 768);
    const std::string bytes = o.str();
    bool unwritten = false;
    auto writeBoth = [&] {
        return writeFile(path(slot), status.data(), status.size(), &unwritten) &&
               writeFile(path(slot) + ".meta", bytes.data(), bytes.size(), &unwritten);
    };
    if (!writeBoth()) {
        if (!unwritten) return false;
        dropPictures();
        if (!writeBoth()) return false;
    }
    fs::remove(fs::u8path(path(slot) + ".view"), ec);  // of the save before; its checksum would give it away too
    return true;
}

bool SaveStore::writePicture(int slot, const std::vector<uint8_t>& status, const Image& picture) {
    if (slot < 0 || slot >= SLOT_COUNT || picture.w != PICTURE_W || picture.h != PICTURE_H ||
        picture.rgba.size() != VIEW_PIXELS * 4)
        return false;
    std::vector<uint8_t> rgb(VIEW_PIXELS * 3);
    for (size_t k = 0; k < VIEW_PIXELS; ++k)
        for (size_t c = 0; c < 3; ++c) rgb[k * 3 + c] = picture.rgba[k * 4 + c];
    std::ostringstream o;
    o.write(VIEW_MAGIC, 4);
    put(o, VIEW_VERSION);
    put(o, uint16_t(PICTURE_W));
    put(o, uint16_t(PICTURE_H));
    put(o, crc32(status.data(), status.size()));
    put(o, crc32(rgb.data(), rgb.size()));
    o.write(reinterpret_cast<const char*>(rgb.data()), std::streamsize(rgb.size()));
    const std::string bytes = o.str();
    return writeFile(path(slot) + ".view", bytes.data(), bytes.size());
}

// To make room: a save is worth more than any picture. What a crash left half written goes too.
void SaveStore::dropPictures() {
    std::error_code ec;
    for (int slot = 0; slot < SLOT_COUNT; ++slot)
        for (const char* const end : {".view", ".view.tmp", ".meta.tmp", ".tmp"})
            fs::remove(fs::u8path(path(slot) + end), ec);
}

std::shared_ptr<const Image> SaveStore::picture(int slot) const {
    if (slot < 0 || slot >= SLOT_COUNT) return nullptr;
    std::ifstream f(fs::u8path(path(slot) + ".view"), std::ios::binary);
    std::vector<uint8_t> rgb(VIEW_PIXELS * 3);
    char magic[4];
    uint8_t version = 0;
    uint16_t w = 0, h = 0;
    uint32_t save = 0, pixels = 0;
    if (!f.read(magic, 4) || std::memcmp(magic, VIEW_MAGIC, 4) != 0 || !get(f, version) || version != VIEW_VERSION ||
        !get(f, w) || !get(f, h) || w != PICTURE_W || h != PICTURE_H || !get(f, save) || !get(f, pixels) ||
        !f.read(reinterpret_cast<char*>(rgb.data()), std::streamsize(rgb.size())) ||
        f.get() != std::ifstream::traits_type::eof() ||
        crc32(rgb.data(), rgb.size()) != pixels)
        return nullptr;
    std::vector<uint8_t> status;
    if (!read(slot, status) || crc32(status.data(), status.size()) != save) return nullptr;
    auto img = std::make_shared<Image>();
    img->w = PICTURE_W;
    img->h = PICTURE_H;
    img->rgba.assign(VIEW_PIXELS * 4, 255);
    for (size_t k = 0; k < VIEW_PIXELS; ++k)
        for (size_t c = 0; c < 3; ++c) img->rgba[k * 4 + c] = rgb[k * 3 + c];
    return img;
}

bool SaveStore::read(int slot, std::vector<uint8_t>& status) const {
    const SlotMeta m = meta(slot);
    if (!m.used || m.damaged) return false;
    std::ifstream f(fs::u8path(path(slot)), std::ios::binary);
    status.assign(STATUS_SIZE, 0);
    return bool(f.read(reinterpret_cast<char*>(status.data()), std::streamsize(STATUS_SIZE)));
}

int SaveStore::newest() const {
    int best = -1;
    int64_t bestAt = 0;
    for (int s = 0; s < SLOT_COUNT; ++s) {
        const SlotMeta m = meta(s);
        if (m.used && !m.damaged && (best < 0 || m.savedAt > bestAt)) {
            best = s;
            bestAt = m.savedAt;
        }
    }
    return best;
}

void SaveStore::migrateLegacy() {
    const fs::path legacy = fs::u8path(dir_) / "STATUS.DTA";
    std::error_code ec;
    if (!fs::exists(legacy, ec) || meta(SLOT1).used) return;
    if (fs::file_size(legacy, ec) != STATUS_SIZE) return;
    std::vector<uint8_t> v(STATUS_SIZE);
    std::ifstream f(legacy, std::ios::binary);
    if (!f.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size()))) return;
    f.close();
    SlotMeta m;
    m.savedAt = fileTime(legacy);
    if (write(SLOT1, v, m)) fs::remove(legacy, ec);
}

bool seasonFromFile(const std::string& name, int& season) {
    std::string up;
    for (char ch : name) up += char(std::toupper(static_cast<unsigned char>(ch)));
    if (up.size() != 10 || up.compare(0, 5, "CUBES") != 0 || up.compare(6, 4, ".GFX") != 0) return false;
    if (up[5] < '0' || up[5] > '3') return false;
    season = up[5] - '0';
    return true;
}

}  // namespace rh
