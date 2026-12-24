#include "artpack.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>
#include <tuple>

#include "report.h"

namespace {
// More than any piece needs, 16-bit PNGs included: a damaged or malicious file
// may claim any size, or unpack to one.
constexpr size_t MAX_ALLOC = size_t(64) << 20;
void* limitedMalloc(size_t n) { return n <= MAX_ALLOC ? std::malloc(n) : nullptr; }
void* limitedRealloc(void* p, size_t n) { return n <= MAX_ALLOC ? std::realloc(p, n) : nullptr; }
}  // namespace

// stb_image v2.34, unmodified, from https://github.com/nothings/stb
// commit 21866938dc8288aec83f31bb02e655a0d3847cd7. Licence at the end of the file.
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#define STBI_MALLOC(n) limitedMalloc(n)
#define STBI_REALLOC(p, n) limitedRealloc(p, n)
#define STBI_FREE(p) std::free(p)
#define STB_IMAGE_IMPLEMENTATION
#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#ifndef __clang__
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif
#include "third_party/stb_image.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace rh {

namespace fs = std::filesystem;

namespace {
constexpr const char* SEASON[4] = {"spring", "winter", "summer", "autumn"};  // by CUBESn.GFX

// The name in lower case, or "" if it isn't plain ASCII (then it's none of ours).
std::string plainName(const fs::path& path) {
    std::string name;
    const fs::path file = path.filename();
    for (const auto c : file.native()) {
        if (c <= 0 || c > 126) return {};
        name += char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    return name;
}

std::string numbered(const std::string& folder, int index, int digits) {
    char name[16];
    std::snprintf(name, sizeof name, "%0*d.png", digits, index);
    return folder + "/" + name;
}

// "characters/", or "characters/side/" and so on.
std::string viewFolder(View view) {
    return view == View::Own ? "characters/" : std::string("characters/") + viewName(view) + "/";
}

std::string manName(int index, View view) {
    std::string folder = viewFolder(view);
    folder.pop_back();
    return numbered(folder, index, 3);
}

std::string betweenName(int from, int to, int n, View view) {
    char name[40];
    std::snprintf(name, sizeof name, "%03d-%03d/%d.png", from, to, n);
    return viewFolder(view) + name;
}

// AAA-BBB: two character frames, or the same one twice.
bool parseChange(const std::string& name, int& from, int& to) {
    if (name.size() != 7 || name[3] != '-') return false;
    for (const size_t i : {0u, 1u, 2u, 4u, 5u, 6u})
        if (name[i] < '0' || name[i] > '9') return false;
    from = std::atoi(name.c_str());
    to = std::atoi(name.c_str() + 4);
    return from < 480 && to < 480;
}

// The folder in characters/ that has a view's pictures; Own if it isn't one.
View folderView(const std::string& name) {
    for (const View view : {View::Side, View::Up, View::Down})
        if (name == viewName(view)) return view;
    return View::Own;
}

// Whose pictures a file in characters/ is one of.
View viewIn(const std::string& key) {
    return key.compare(0, 11, "characters/") == 0 ? folderView(key.substr(11, key.find('/', 11) - 11)) : View::Own;
}

// "characters/AAA-BBB/N.png", or the same in a view's folder. count is left alone.
bool isBetween(const std::string& key, ArtPack::Change& change) {
    if (key.compare(0, 11, "characters/") != 0) return false;
    change.view = viewIn(key);
    if (!parseChange(key.substr(viewFolder(change.view).size(), 7), change.from, change.to)) return false;
    for (int n = 1; n <= ArtPack::MAX_BETWEENS; ++n)
        if (key == betweenName(change.from, change.to, n, change.view)) return true;
    return false;
}
bool isBetween(const std::string& key) {
    ArtPack::Change change{0, 0, 0};
    return isBetween(key, change);
}

bool endsWith(const std::string& s, const std::string& end) {
    return s.size() > end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

// The file's bytes; empty, and why, if it can't be read.
std::vector<uint8_t> readFile(const fs::path& path, std::string& why) {
    try {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = in ? std::streamoff(in.tellg()) : -1;
        if (size < 0 || size > std::streamoff(MAX_ALLOC)) {
            why = size < 0 ? "can't be opened" : "too large";
            return {};
        }
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        in.seekg(0);
        if (in.read(reinterpret_cast<char*>(bytes.data()), size)) return bytes;
        why = "can't be read";
    } catch (const std::exception& ex) {
        why = ex.what();
    }
    return {};
}

// The name of one of the pieces in artpack.h.
bool isPiece(const std::string& key) {
    auto oneOf = [&](const std::string& folder, int count, int digits) {
        const size_t at = folder.size() + 1;
        if (key.size() != at + size_t(digits) + 4 || key.compare(0, at, folder + "/") != 0) return false;
        for (int i = 0; i < count; ++i)
            if (key == numbered(folder, i, digits)) return true;
        return false;
    };
    for (const char* season : SEASON)
        if (oneOf(std::string("tiles/") + season, 60, 2)) return true;
    for (const View view : {View::Side, View::Up, View::Down})
        if (oneOf(std::string("characters/") + viewName(view), 480, 3)) return true;
    if (key.compare(0, 3, "ui/") == 0) return key == "ui/font.ttf" || endsWith(key, ".png");
    return key == "backdrop.png" || oneOf("characters", 480, 3) || oneOf("icons", 100, 2) || isBetween(key);
}

// nullptr, and why, if it isn't a w x h PNG.
std::unique_ptr<Image> decode(const std::vector<uint8_t>& file, int w, int h, std::string& why) {
    int fw = 0, fh = 0, channels = 0;
    if (!stbi_info_from_memory(file.data(), int(file.size()), &fw, &fh, &channels)) {
        why = stbi_failure_reason();
        return nullptr;
    }
    if (fw != w || fh != h) {  // checked before anything is allocated for it
        why = std::to_string(fw) + "x" + std::to_string(fh) + " instead of " + std::to_string(w) + "x" +
              std::to_string(h);
        return nullptr;
    }
    const std::unique_ptr<stbi_uc, void (*)(void*)> px(
        stbi_load_from_memory(file.data(), int(file.size()), &fw, &fh, &channels, 4), stbi_image_free);
    if (!px) {
        why = stbi_failure_reason();
        return nullptr;
    }
    return std::make_unique<Image>(Image{w, h, {px.get(), px.get() + size_t(w) * size_t(h) * 4}});
}
}  // namespace

ArtPack::ArtPack(std::string dir) {
    try {
        const fs::path top = fs::u8path(dir);
        std::error_code ec;
        if (!fs::is_directory(top, ec)) {
            logLine(("Art pack: there is no folder " + dir + ", using the original art").c_str());
            return;
        }
        const bool listed = addFolder(top, "");
        findChanges();
        if (listed && files_.empty())  // likely a mistake, such as a pack one folder too deep
            logLine(("Art pack: nothing usable in " + dir + ", using the original art").c_str());
    } catch (const std::exception& ex) {
        logLine(("Art pack: " + dir + ": " + ex.what()).c_str());
    }
}

bool ArtPack::addFolder(const fs::path& folder, const std::string& key) {
    std::error_code ec;
    std::vector<fs::directory_entry> found;  // they know what they are without asking the disk for each
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) found.push_back(*it);
    const bool listed = !ec;
    if (!listed)
        logLine(("Art pack: can't list " + (key.empty() ? folder.u8string() : key) + ": " + ec.message()).c_str());
    // Names that differ only in capitals can both be here: the first one wins,
    // whatever order the disk lists them in.
    std::sort(found.begin(), found.end(),
              [](const fs::directory_entry& a, const fs::directory_entry& b) {
                  return a.path().filename().native() < b.path().filename().native();
              });
    for (const fs::directory_entry& entry : found) {
        const fs::path& path = entry.path();
        const std::string name = plainName(path);
        if (name.empty()) continue;
        std::error_code unreadable;
        const bool isFolder = entry.is_directory(unreadable);
        // The only folders with pieces in them.
        int from = 0, to = 0;
        const bool characters = key == "characters/" || (viewIn(key) != View::Own && key == viewFolder(viewIn(key)));
        if (isFolder && (key.empty() ? name == "tiles" || name == "characters" || name == "icons" || name == "ui"
                                     : key == "tiles/" || (characters && parseChange(name, from, to)) ||
                                           (key == "characters/" && folderView(name) != View::Own)))
            addFolder(path, key + name + "/");
        else if (!isFolder && isPiece(key + name))
            files_.emplace(key + name, File{path, false, nullptr});
    }
    return listed;
}

// Counts the in-betweens of each change, and forgets those after a gap.
void ArtPack::findChanges() {
    for (auto it = files_.begin(); it != files_.end();) {
        Change change{0, 0, 0};
        if (!isBetween(it->first, change)) {
            ++it;
            continue;
        }
        const std::string folder = it->first.substr(0, it->first.rfind('/') + 1);  // "characters/AAA-BBB/"
        while (files_.count(betweenName(change.from, change.to, change.count + 1, change.view))) ++change.count;
        bool gap = false;
        while (it != files_.end() && it->first.compare(0, folder.size(), folder) == 0) {
            const bool used = std::atoi(it->first.c_str() + folder.size()) <= change.count;
            gap |= !used;
            it = used ? std::next(it) : files_.erase(it);
        }
        if (gap)
            logLine(("Art pack: " + folder + ": there is no " + std::to_string(change.count + 1) +
                     ".png, so the pictures after it aren't used").c_str());
        if (change.count > 0) changes_.push_back(change);
    }
    std::sort(changes_.begin(), changes_.end(), [](const Change& a, const Change& b) {
        return std::tie(a.view, a.from, a.to) < std::tie(b.view, b.from, b.to);
    });
}

const Image* ArtPack::get(const std::string& key, int w, int h) {
    const auto found = files_.find(key);
    if (found == files_.end() || found->second.rejected) return nullptr;
    File& file = found->second;
    if (file.image) return file.image.get();
    std::string why;
    const std::vector<uint8_t> bytes = readFile(file.path, why);
    try {
        if (why.empty()) file.image = decode(bytes, w, h, why);
    } catch (const std::exception& ex) {
        why = ex.what();
    }
    if (file.image) decoded_.push_back(&file);
    else reject(file, key, why);
    return file.image.get();
}

void ArtPack::reject(File& file, const std::string& key, const std::string& why) {
    file.rejected = true;
    ++problems_;
    logLine(("Art pack: " + key + ": " + why +
             (isBetween(key)               ? ", showing the nearest frame"
              : viewIn(key) != View::Own ? ", using the ordinary frame"
              : key.rfind("ui/portrait-hurt", 0) == 0 || key.rfind("ui/portrait-weak", 0) == 0
                  ? ", using another portrait"
                                         : ", using the original")).c_str());
}

bool ArtPack::hasUi() const {
    const auto first = files_.lower_bound("ui/");
    return first != files_.end() && first->first.compare(0, 3, "ui/") == 0;
}

std::vector<uint8_t> ArtPack::uiFont() {
    const auto found = files_.find("ui/font.ttf");
    if (found == files_.end() || found->second.rejected) return {};
    std::string why;
    std::vector<uint8_t> bytes = readFile(found->second.path, why);
    if (why.empty() && bytes.empty()) why = "is empty";
    if (!why.empty()) reject(found->second, found->first, why);
    return bytes;
}

const Image* ArtPack::cube(int cubesFile, int index) {
    if (cubesFile < 0 || cubesFile > 3 || index < 0 || index >= 60) return nullptr;
    if (cubesFile != cubesFile_) {
        for (auto& [key, file] : files_)
            if (key.compare(0, 6, "tiles/") == 0) file.image.reset();
        cubesFile_ = cubesFile;
    }
    return get(numbered(std::string("tiles/") + SEASON[cubesFile], index, 2), TILE_W, TILE_H);
}

const Image* ArtPack::man(int index, View view) {
    return index < 0 || index >= 480 ? nullptr : get(manName(index, view), FRAME_W, FRAME_H);
}

bool ArtPack::hasMan(int index, View view) const { return files_.count(manName(index, view)) > 0; }

const Image* ArtPack::icon(int index) {
    return index < 0 || index >= 100 ? nullptr : get(numbered("icons", index, 2), FRAME_W, FRAME_H);
}

const Image* ArtPack::backdrop() { return get("backdrop.png", BACKDROP_W, BACKDROP_H); }

const Image* ArtPack::between(int from, int to, int n, View view) {
    return get(betweenName(from, to, n, view), FRAME_W, FRAME_H);  // any other name isn't in files_
}

void ArtPack::freeImages() {
    for (File* file : decoded_) file->image.reset();
    decoded_.clear();
}

}  // namespace rh
