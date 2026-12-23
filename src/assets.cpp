#include "assets.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace rh {

static std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

DataDir::DataDir(std::string path) : path_(std::move(path)) {}

std::string DataDir::resolve(const std::string& dosName) const {
    std::error_code ec;
    fs::path direct = fs::u8path(path_) / dosName;
    if (fs::is_regular_file(direct, ec)) return direct.u8string();
    const std::string want = upper(dosName);
    for (const auto& e : fs::directory_iterator(fs::u8path(path_), ec)) {
        if (e.is_regular_file(ec) && upper(e.path().filename().u8string()) == want) return e.path().u8string();
    }
    return {};
}

Bytes DataDir::read(const std::string& dosName) const {
    const std::string p = resolve(dosName);
    if (p.empty()) throw std::runtime_error("Missing data file: " + dosName + " in " + path_);
    std::ifstream f(fs::u8path(p), std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

Bytes rleDecode(const uint8_t* src, size_t len, size_t limit, size_t* consumed) {
    Bytes out;
    out.reserve(limit);
    size_t p = 0;
    while (p < len && out.size() < limit) {
        const uint8_t b = src[p++];
        if (b == 0xFF) break;
        if (b & 0x80) {
            if (p >= len) break;
            const uint8_t v = src[p++];
            const size_t n = std::min<size_t>(b & 0x7F, limit - out.size());
            out.insert(out.end(), n, v);
        } else {
            const size_t n = std::min<size_t>({static_cast<size_t>(b), limit - out.size(), len - p});
            out.insert(out.end(), src + p, src + p + n);
            p += b;
        }
    }
    if (consumed) *consumed = p;
    return out;
}

Palette paletteFromVga(const uint8_t* vga) {
    Palette pal;
    for (int i = 0; i < 768; ++i) {
        const int v = vga[i] & 0x3F;
        pal.rgb[i] = static_cast<uint8_t>((v << 2) | (v >> 4));
    }
    return pal;
}

Picture loadPicture(const DataDir& dir, const std::string& name) {
    const Bytes raw = dir.read(name);
    if (raw.size() < 768) throw std::runtime_error("Truncated picture: " + name);
    Picture pic;
    pic.palette = paletteFromVga(raw.data());
    pic.pixels = rleDecode(raw.data() + 768, raw.size() - 768, 320 * 200);
    pic.pixels.resize(320 * 200, 0);
    return pic;
}

CubeSet loadCubes(const DataDir& dir, int season) {
    const std::string name = "CUBES" + std::to_string(season & 3) + ".GFX";
    const Bytes raw = dir.read(name);
    CubeSet set;
    set.pixels = rleDecode(raw.data(), raw.size(), CubeSet::COUNT * CubeSet::W * CubeSet::H);
    set.pixels.resize(CubeSet::COUNT * CubeSet::W * CubeSet::H, 0);
    return set;
}

IsoMap loadIsoMap(const DataDir& dir) {
    IsoMap m;
    m.cells = dir.read("ISOMAP.DTA");
    m.cells.resize(IsoMap::SIZE * IsoMap::SIZE * 4, 0xFF);
    return m;
}

Bytes loadSheet(const DataDir& dir, const std::string& name, size_t limit) {
    const Bytes raw = dir.read(name);
    Bytes px = rleDecode(raw.data(), raw.size(), limit);
    px.resize(limit, 0);
    return px;
}

SpriteSheet loadSprites(const DataDir& dir, const std::string& name, size_t limit) {
    SpriteSheet s;
    s.pixels = loadSheet(dir, name, limit);
    return s;
}

}  // namespace rh
