// Unit tests for the save slot files (src/saves.h).
#ifndef _WIN32
#include <sys/resource.h>
#endif

#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "artpack.h"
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

static Image view(uint8_t seed) {
    Image img;
    img.w = PICTURE_W;
    img.h = PICTURE_H;
    for (int k = 0; k < img.w * img.h; ++k)
        for (const int c : {k * 3 + seed, k / 7, seed * 9, 255}) img.rgba.push_back(uint8_t(c));
    return img;
}

static std::vector<char> bytesOf(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static void put(const std::string& path, const std::vector<char>& b) {
    std::ofstream f(path, std::ios::binary);
    f.write(b.data(), std::streamsize(b.size()));
}

static void test_picture_roundtrips_in_a_file_of_its_own() {
    SaveStore s(freshDir("picture"));
    SlotMeta m;
    m.savedAt = 9;
    CHECK(!s.picture(SLOT1));
    CHECK(s.write(SLOT1, statusBytes(1), m));
    const auto before = bytesOf(s.path(SLOT1)), metaBefore = bytesOf(s.path(SLOT1) + ".meta");
    CHECK(!s.picture(SLOT1));  // as a save of an older build
    const Image img = view(3);
    CHECK(s.write(SLOT1, statusBytes(1), m) && s.writePicture(SLOT1, statusBytes(1), img));
    const auto back = s.picture(SLOT1);
    CHECK(back && back->w == PICTURE_W && back->h == PICTURE_H && back->rgba == img.rgba);
    // What older builds read is byte for byte what it was.
    CHECK(bytesOf(s.path(SLOT1)) == before && bytesOf(s.path(SLOT1) + ".meta") == metaBefore);
    CHECK(!s.picture(SLOT1 + 1) && !s.picture(-1) && !s.picture(SLOT_COUNT));
}

static void test_picture_of_another_save_is_not_shown() {
    SaveStore s(freshDir("stale"));
    SlotMeta m;
    const Image img = view(3);
    CHECK(s.write(QUICK, statusBytes(1), m) && s.writePicture(QUICK, statusBytes(1), img));
    const auto picture = bytesOf(s.path(QUICK) + ".view");
    // An older build writes the two files it knows, the clock says the same.
    CHECK(s.write(QUICK, statusBytes(2), m));
    CHECK(!fs::exists(s.path(QUICK) + ".view"));  // ours tidies up
    put(s.path(QUICK) + ".view", picture);
    CHECK(!s.picture(QUICK));
    CHECK(s.write(QUICK, statusBytes(1), m));  // the save it belongs to is back, say from a copy
    put(s.path(QUICK) + ".view", picture);
    CHECK(s.picture(QUICK));
}

static void test_damaged_pictures_are_not_shown() {
    SaveStore s(freshDir("badpicture"));
    const Image img = view(3);
    CHECK(s.write(SLOT1, statusBytes(1), SlotMeta()) && s.writePicture(SLOT1, statusBytes(1), img));
    const std::string path = s.path(SLOT1) + ".view";
    const auto good = bytesOf(path);
    for (const size_t at : {size_t(0), size_t(4), size_t(5), size_t(7), size_t(10), size_t(14), size_t(18),
                            good.size() / 2, good.size() - 1}) {
        auto bad = good;
        bad[at] = char(bad[at] ^ 0x10);
        put(path, bad);
        CHECK(!s.picture(SLOT1));
    }
    for (const size_t n : {size_t(0), size_t(3), size_t(12), good.size() / 2, good.size() - 1}) {
        put(path, {good.begin(), good.begin() + std::ptrdiff_t(n)});
        CHECK(!s.picture(SLOT1));
    }
    auto longer = good;
    longer.push_back(0);
    put(path, longer);
    CHECK(!s.picture(SLOT1));
    CHECK(s.meta(SLOT1).used && !s.meta(SLOT1).damaged);  // the save itself is fine
    put(path, good);
    CHECK(s.picture(SLOT1));
    Image small = img;  // not the size there is room for
    small.w = 10;
    CHECK(!s.writePicture(SLOT1, statusBytes(1), small));
    CHECK(!s.writePicture(-1, statusBytes(1), img) && !s.writePicture(SLOT_COUNT, statusBytes(1), img));
}

// ---- a save is worth more than its picture ----

static int tmpFiles(const std::string& dir) {
    int n = 0;
    for (const auto& e : fs::directory_iterator(dir)) n += e.is_regular_file() && e.path().extension() == ".tmp";
    return n;
}

static void test_a_picture_that_cannot_be_written_does_no_harm() {
    const std::string dir = freshDir("nopicture");
    SaveStore s(dir);
    SlotMeta m;
    m.savedAt = 1;
    const Image img = view(3);
    CHECK(s.write(SLOT1, statusBytes(1), m) && s.writePicture(SLOT1, statusBytes(1), img));
    fs::create_directories(s.path(SLOT1) + ".view.tmp/in the way");
    m.savedAt = 2;
    CHECK(s.write(SLOT1, statusBytes(2), m));
    CHECK(!s.writePicture(SLOT1, statusBytes(2), img));
    std::vector<uint8_t> back;
    CHECK(s.read(SLOT1, back) && back == statusBytes(2) && s.meta(SLOT1).savedAt == 2 && s.newest() == SLOT1);
    CHECK(!s.picture(SLOT1) && tmpFiles(dir) == 0);
}

static void test_failed_writes_leave_nothing_behind() {
    const std::string dir = freshDir("leftovers");
    SaveStore s(dir);
    const Image img = view(3);
    SlotMeta m;
    m.savedAt = 1;
    CHECK(s.write(SLOT1, statusBytes(1), m));
    fs::create_directories(s.path(SLOT1) + ".view/in the way");  // written, but can't be put in its place
    CHECK(!s.writePicture(SLOT1, statusBytes(1), img) && tmpFiles(dir) == 0);
    fs::create_directories(s.path(SLOT1 + 1) + "/in the way");
    CHECK(!s.write(SLOT1 + 1, statusBytes(1), m) && tmpFiles(dir) == 0);
    fs::create_directories(s.path(SLOT1 + 2) + ".meta/in the way");
    CHECK(!s.write(SLOT1 + 2, statusBytes(1), m) && tmpFiles(dir) == 0);
}

// No room, say: the pictures go, and the save is tried once more.
static void test_pictures_make_way_for_a_save() {
    for (const char* const file : {".tmp", ".meta.tmp"}) {
        const std::string dir = freshDir("retry");
        SaveStore s(dir);
        const Image img = view(3);
        SlotMeta m;
        for (const int slot : {int(QUICK), int(SLOT1)}) {
            m.savedAt = slot;
            CHECK(s.write(slot, statusBytes(uint8_t(slot)), m) &&
                  s.writePicture(slot, statusBytes(uint8_t(slot)), img));
        }
        m.savedAt = 50;
        CHECK(s.write(AUTO, statusBytes(9), m) && s.picture(QUICK) && s.picture(SLOT1));  // no need: they stay
        fs::create_directories(s.path(SLOT1) + file);  // in the way at first; an empty folder goes with the pictures
        m.savedAt = 60;
        CHECK(s.write(SLOT1, statusBytes(7), m));
        std::vector<uint8_t> back;
        CHECK(s.read(SLOT1, back) && back == statusBytes(7) && s.meta(SLOT1).savedAt == 60 && s.newest() == SLOT1);
        CHECK(!fs::exists(s.path(QUICK) + ".view") && !fs::exists(s.path(SLOT1) + ".view") && tmpFiles(dir) == 0);
        CHECK(s.read(QUICK, back) && back == statusBytes(QUICK));
    }
}

// Somebody else holds the file (Windows): room is not what is missing, so the pictures stay.
static void test_a_refused_rename_costs_no_pictures() {
    for (const char* const file : {"", ".meta"}) {
        const std::string dir = freshDir("refused");
        SaveStore s(dir);
        CHECK(s.write(QUICK, statusBytes(1), SlotMeta()) && s.writePicture(QUICK, statusBytes(1), view(3)));
        fs::create_directories(s.path(SLOT1) + file + "/in the way");
        CHECK(!s.write(SLOT1, statusBytes(2), SlotMeta()));
        CHECK(s.picture(QUICK) && tmpFiles(dir) == 0);
    }
}

// Paths are UTF-8, on Windows too, where a plain string would be taken for another code page's.
static void test_a_folder_with_other_letters() {
    const fs::path folder = fs::temp_directory_path() / fs::u8path(u8"rh_saves_test_Jos\u00e9 \u5f13");
    fs::remove_all(folder);
    SaveStore s((folder / "saves").u8string());
    SlotMeta m;
    m.savedAt = 7;
    CHECK(s.write(SLOT1, statusBytes(1), m) && s.writePicture(SLOT1, statusBytes(1), view(3)));
    for (const char* const file : {"slot1.sav", "slot1.sav.meta", "slot1.sav.view"})
        CHECK(fs::exists(folder / "saves" / file));
    std::vector<uint8_t> back;
    CHECK(s.read(SLOT1, back) && back == statusBytes(1) && s.meta(SLOT1).savedAt == 7 && s.picture(SLOT1));
    CHECK(fs::u8path(s.path(SLOT1)) == folder / "saves" / "slot1.sav");
    fs::rename(folder / "saves/slot1.sav", folder / "saves/STATUS.DTA");
    s.migrateLegacy();
    CHECK(s.read(SLOT1, back) && back == statusBytes(1) && !fs::exists(folder / "saves/STATUS.DTA"));
    fs::remove_all(folder);
}

// A small file is still in the stream's buffer when all is written: no room shows only as it is closed.
static void test_the_last_flush_counts() {
    if (!fs::exists("/dev/full")) return;  // Linux: writing to it always fails so
    const std::string dir = freshDir("flush");
    SaveStore s(dir);
    SlotMeta m;
    m.savedAt = 1;
    CHECK(s.write(SLOT1, statusBytes(1), m));
    fs::create_symlink("/dev/full", s.path(SLOT1) + ".meta.tmp");
    m.savedAt = 2;
    CHECK(s.write(SLOT1, statusBytes(2), m));  // once that is out of the way
    CHECK(s.meta(SLOT1).savedAt == 2 && !fs::is_symlink(s.path(SLOT1) + ".meta") && tmpFiles(dir) == 0);
}

#ifndef _WIN32
// The file system stops a file half way: neither half a picture nor half a save.
static void test_short_files_are_failures() {
    const std::string dir = freshDir("short");
    SaveStore s(dir);
    const Image img = view(3);
    SlotMeta m;
    m.savedAt = 1;
    CHECK(s.write(SLOT1, statusBytes(1), m));
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit was{};
    getrlimit(RLIMIT_FSIZE, &was);
    rlimit now = was;
    auto limit = [&](rlim_t n) {
        now.rlim_cur = n;
        setrlimit(RLIMIT_FSIZE, &now);
    };
    limit(100000);
    m.savedAt = 2;
    CHECK(s.write(SLOT1, statusBytes(2), m) && !s.writePicture(SLOT1, statusBytes(2), img));
    CHECK(tmpFiles(dir) == 0 && !fs::exists(s.path(SLOT1) + ".view"));
    m.savedAt = 3;
    for (const size_t missing : {size_t(1), size_t(100), size_t(5000)}) {
        limit(rlim_t(STATUS_SIZE - missing));
        CHECK(!s.write(SLOT1, statusBytes(3), m));
    }
    limit(was.rlim_cur);
    std::vector<uint8_t> back;
    CHECK(s.read(SLOT1, back) && back == statusBytes(2) && s.meta(SLOT1).savedAt == 2 && tmpFiles(dir) == 0);
}
#endif

int main() {
    test_picture_roundtrips_in_a_file_of_its_own();
    test_picture_of_another_save_is_not_shown();
    test_damaged_pictures_are_not_shown();
    test_a_picture_that_cannot_be_written_does_no_harm();
    test_failed_writes_leave_nothing_behind();
    test_pictures_make_way_for_a_save();
    test_a_refused_rename_costs_no_pictures();
    test_a_folder_with_other_letters();
    test_the_last_flush_counts();
#ifndef _WIN32
    test_short_files_are_failures();
#endif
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
