// Unit tests for the save slot files (src/saves.h).
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "saves.h"

using namespace rh;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(expr)                                                                       \
    do {                                                                                  \
        if (!(expr)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
            ++failures;                                                                   \
        }                                                                                 \
    } while (0)

namespace {
std::string freshDir(const char* name) {
    const fs::path p = fs::temp_directory_path() / (std::string("rh_saves_test_") + name);
    fs::remove_all(p);
    fs::create_directories(p);
    return p.string();
}

std::vector<uint8_t> statusBytes(uint8_t seed) {
    std::vector<uint8_t> v(STATUS_SIZE);
    for (size_t i = 0; i < v.size(); ++i) v[i] = uint8_t(i * 7 + seed);
    return v;
}

void writeRaw(const std::string& path, size_t n) {
    std::ofstream f(path, std::ios::binary);
    std::vector<char> b(n, 1);
    f.write(b.data(), std::streamsize(n));
}
}  // namespace

static void test_write_then_read_roundtrips_data_and_meta() {
    SaveStore s(freshDir("roundtrip"));
    SlotMeta m;
    m.savedAt = 1000;
    m.season = 2;
    m.thumbW = 4;
    m.thumbH = 2;
    m.thumb = {1, 2, 3, 4, 5, 6, 7, 8};
    m.pal[3] = 63;
    CHECK(s.write(SLOT1 + 1, statusBytes(5), m));
    const SlotMeta r = s.meta(SLOT1 + 1);
    CHECK(r.used && !r.damaged);
    CHECK(r.savedAt == 1000);
    CHECK(r.season == 2);
    CHECK(r.thumbW == 4 && r.thumbH == 2 && r.thumb == m.thumb);
    CHECK(r.pal[3] == 63);
    std::vector<uint8_t> back;
    CHECK(s.read(SLOT1 + 1, back));
    CHECK(back == statusBytes(5));
    CHECK(!s.meta(SLOT1).used);
}

static void test_newest_picks_latest_valid_save() {
    SaveStore s(freshDir("newest"));
    CHECK(s.newest() == -1);
    SlotMeta a, b;
    a.savedAt = 100;
    b.savedAt = 200;
    s.write(SLOT1, statusBytes(1), b);
    s.write(QUICK, statusBytes(2), a);
    CHECK(s.newest() == SLOT1);
}

static void test_wrong_size_save_is_damaged_and_never_loaded() {
    const std::string dir = freshDir("damaged");
    SaveStore s(dir);
    writeRaw(s.path(SLOT1 + 1), 100);
    const SlotMeta r = s.meta(SLOT1 + 1);
    CHECK(r.damaged);
    std::vector<uint8_t> back;
    CHECK(!s.read(SLOT1 + 1, back));
    CHECK(s.newest() == -1);
}

static void test_save_without_meta_still_loads() {
    SaveStore s(freshDir("nometa"));
    {
        std::ofstream f(s.path(SLOT1 + 2), std::ios::binary);
        const auto v = statusBytes(9);
        f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size()));
    }
    const SlotMeta r = s.meta(SLOT1 + 2);
    CHECK(r.used && !r.damaged);
    CHECK(r.season == -1);
    CHECK(r.savedAt > 0);  // the file's time
    CHECK(r.thumbW == 0);
    CHECK(s.newest() == SLOT1 + 2);
}

static void test_legacy_status_becomes_slot1() {
    const std::string dir = freshDir("legacy");
    {
        std::ofstream f(fs::path(dir) / "STATUS.DTA", std::ios::binary);
        const auto v = statusBytes(3);
        f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size()));
    }
    SaveStore s(dir);
    s.migrateLegacy();
    CHECK(fs::exists(s.path(SLOT1)));
    CHECK(!fs::exists(fs::path(dir) / "STATUS.DTA"));
    std::vector<uint8_t> back;
    CHECK(s.read(SLOT1, back) && back == statusBytes(3));
}

static void test_season_from_cubes_file() {
    int season = -1;
    CHECK(seasonFromFile("cubes2.gfx", season) && season == 2);
    CHECK(seasonFromFile("CUBES0.GFX", season) && season == 0);
    CHECK(!seasonFromFile("SCREEN.GFX", season));
    CHECK(!seasonFromFile("CUBES7.GFX", season));
}

static void test_labels() {
    CHECK(std::string(SaveStore::label(QUICK)) == "Quicksave");
    CHECK(std::string(SaveStore::label(AUTO)) == "Autosave");
    CHECK(std::string(SaveStore::label(SLOT1 + 4)) == "Slot 5");
}

static void test_year_and_day_roundtrip() {
    SaveStore s(freshDir("yearday"));
    SlotMeta m;
    m.savedAt = 5;
    m.season = 2;
    m.year = 3;
    m.day = 41;
    s.write(QUICK, statusBytes(4), m);
    const SlotMeta r = s.meta(QUICK);
    CHECK(r.year == 3 && r.day == 41 && r.season == 2);
}

static void test_version1_meta_season_converted_from_cubes_digit() {
    SaveStore s(freshDir("metav1"));
    {
        std::ofstream f(s.path(SLOT1), std::ios::binary);
        const auto v = statusBytes(2);
        f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size()));
    }
    {
        std::ofstream f(s.path(SLOT1) + ".meta", std::ios::binary);
        f.write("RHSM", 4);
        const uint8_t version = 1;
        const int64_t at = 77;
        const int32_t season = 1;  // CUBES1 = Winter
        const uint16_t w = 0, h = 0;
        f.write(reinterpret_cast<const char*>(&version), 1);
        f.write(reinterpret_cast<const char*>(&at), 8);
        f.write(reinterpret_cast<const char*>(&season), 4);
        f.write(reinterpret_cast<const char*>(&w), 2);
        f.write(reinterpret_cast<const char*>(&h), 2);
        const std::vector<char> pal(768, 0);
        f.write(pal.data(), 768);
    }
    const SlotMeta r = s.meta(SLOT1);
    CHECK(r.savedAt == 77);
    CHECK(r.season == 3);
    CHECK(r.year == 1 && r.day == 0);
}

int main() {
    test_year_and_day_roundtrip();
    test_version1_meta_season_converted_from_cubes_digit();
    test_write_then_read_roundtrips_data_and_meta();
    test_newest_picks_latest_valid_save();
    test_wrong_size_save_is_damaged_and_never_loaded();
    test_save_without_meta_still_loads();
    test_legacy_status_becomes_slot1();
    test_season_from_cubes_file();
    test_labels();
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("saves: all tests passed");
    return 0;
}
