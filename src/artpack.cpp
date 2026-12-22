#include "artpack.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>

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
    return key == "backdrop.png" || oneOf("characters", 480, 3) || oneOf("icons", 100, 2);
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
        if (addFolder(top, "") && files_.empty())  // likely a mistake, such as a pack one folder too deep
            logLine(("Art pack: nothing usable in " + dir + ", using the original art").c_str());
    } catch (const std::exception& ex) {
        logLine(("Art pack: " + dir + ": " + ex.what()).c_str());
    }
}

bool ArtPack::addFolder(const fs::path& folder, const std::string& key) {
    std::error_code ec;
    std::vector<fs::path> found;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) found.push_back(it->path());
    const bool listed = !ec;
    if (!listed)
        logLine(("Art pack: can't list " + (key.empty() ? folder.u8string() : key) + ": " + ec.message()).c_str());
    // Names that differ only in capitals can both be here: the first one wins,
    // whatever order the disk lists them in.
    std::sort(found.begin(), found.end(),
              [](const fs::path& a, const fs::path& b) { return a.filename().native() < b.filename().native(); });
    for (const fs::path& path : found) {
        const std::string name = plainName(path);
        if (name.empty()) continue;
        std::error_code unreadable;
        const bool isFolder = fs::is_directory(path, unreadable);
        // The only folders with pieces in them.
        if (isFolder && (key.empty() ? name == "tiles" || name == "characters" || name == "icons" : key == "tiles/"))
            addFolder(path, key + name + "/");
        else if (!isFolder && isPiece(key + name))
            files_.emplace(key + name, File{path, false, nullptr});
    }
    return listed;
}

const Image* ArtPack::get(const std::string& key, int w, int h) {
    const auto found = files_.find(key);
    if (found == files_.end() || found->second.rejected) return nullptr;
    File& file = found->second;
    if (file.image) return file.image.get();
    std::string why;
    try {
        std::ifstream in(file.path, std::ios::binary | std::ios::ate);
        const std::streamoff size = in ? std::streamoff(in.tellg()) : -1;
        if (size < 0 || size > std::streamoff(MAX_ALLOC)) {
            why = size < 0 ? "can't be opened" : "too large";
        } else {
            std::vector<uint8_t> bytes(static_cast<size_t>(size));
            in.seekg(0);
            if (in.read(reinterpret_cast<char*>(bytes.data()), size)) file.image = decode(bytes, w, h, why);
            else why = "can't be read";
        }
    } catch (const std::exception& ex) {
        why = ex.what();
    }
    if (!file.image) {
        file.rejected = true;
        ++problems_;
        logLine(("Art pack: " + key + ": " + why + ", using the original").c_str());
    }
    return file.image.get();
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

const Image* ArtPack::man(int index) {
    return index < 0 || index >= 480 ? nullptr : get(numbered("characters", index, 3), FRAME_W, FRAME_H);
}

const Image* ArtPack::icon(int index) {
    return index < 0 || index >= 100 ? nullptr : get(numbered("icons", index, 2), FRAME_W, FRAME_H);
}

const Image* ArtPack::backdrop() { return get("backdrop.png", BACKDROP_W, BACKDROP_H); }

void ArtPack::freeImages() {
    for (auto& [key, file] : files_) file.image.reset();
}

}  // namespace rh
