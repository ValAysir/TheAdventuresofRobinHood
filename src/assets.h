// Loaders for the original DOS data files of The Adventures of Robin Hood (1991).
// Formats are documented in docs/FORMATS.md.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace rh {

using Bytes = std::vector<uint8_t>;

struct Palette {
    std::array<uint8_t, 768> rgb{};  // 8-bit per channel, expanded from VGA 6-bit
};

// Full-screen picture: optional palette + 320x200 8-bit indexed pixels.
struct Picture {
    Palette palette;
    Bytes pixels;  // 320*200
};

// 32x32 isometric cube graphics, 60 per season file (CUBESn.GFX), 1 KB each
// (ISOVGA 0080:49A9 indexes cube*1024 into a 0xF000 buffer).
struct CubeSet {
    static constexpr int W = 32, H = 32, COUNT = 60;
    Bytes pixels;  // COUNT * W * H, index 0 is transparent
    const uint8_t* cube(int i) const { return pixels.data() + (i % COUNT) * W * H; }
};

// 16x16 sprite frames, 256 bytes each (ISOVGA 0080:4AFC).
struct SpriteSheet {
    static constexpr int W = 16, H = 16;
    Bytes pixels;
    int count() const { return int(pixels.size() / (W * H)); }
    const uint8_t* frame(int i) const { return pixels.data() + i * W * H; }
};

// ISOMAP.DTA: 64x64 cells, 4 bytes per cell.
struct IsoMap {
    static constexpr int SIZE = 64;
    Bytes cells;  // SIZE*SIZE*4
    const uint8_t* cell(int x, int y) const { return cells.data() + (y * SIZE + x) * 4; }
};

// Locates files in the data directory case-insensitively (DOS names on Linux).
class DataDir {
public:
    explicit DataDir(std::string path);  // UTF-8, as is what resolve() returns
    const std::string& path() const { return path_; }
    std::string resolve(const std::string& dosName) const;  // empty if missing
    Bytes read(const std::string& dosName) const;            // throws on failure
    bool exists(const std::string& dosName) const { return !resolve(dosName).empty(); }

private:
    std::string path_;
};

// RLE used by every compressed file: 0xFF ends the stream, n<0x80 copies n
// literal bytes, n>=0x80 repeats the next byte (n&0x7F) times. Output is
// clamped to `limit` bytes as the original loader does.
Bytes rleDecode(const uint8_t* src, size_t len, size_t limit, size_t* consumed = nullptr);

Palette paletteFromVga(const uint8_t* vga6bit);
Picture loadPicture(const DataDir& dir, const std::string& name);  // *.GFX full screens
CubeSet loadCubes(const DataDir& dir, int season);                  // CUBES0..3.GFX
IsoMap loadIsoMap(const DataDir& dir);
Bytes loadSheet(const DataDir& dir, const std::string& name, size_t limit);  // raw RLE sheet
SpriteSheet loadSprites(const DataDir& dir, const std::string& name, size_t limit);  // *.VGA

}  // namespace rh
