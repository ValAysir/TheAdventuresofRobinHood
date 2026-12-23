#include "uifont.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <utility>

// stb_truetype v1.26, unmodified, from https://github.com/nothings/stb
// commit c0c982601f40183e74d84a61237e968dca08380e. Licence at the end of the file.
#define STBTT_STATIC
#define STBTT_assert(x) ((void)(x))
#define STB_TRUETYPE_IMPLEMENTATION
#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4505)  // unused functions are reported at the end of the file
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "third_party/stb_truetype.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#pragma warning(disable : 4505)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace rh {

namespace {

// Numbers of the file, big-endian; 0 outside it.
struct Reader {
    const std::vector<uint8_t>& file;
    uint32_t u8(size_t at) const { return at < file.size() ? file[at] : 0; }
    uint32_t u16(size_t at) const { return u8(at) << 8 | u8(at + 1); }
    uint32_t u32(size_t at) const { return u16(at) << 16 | u16(at + 2); }
};

struct Table { size_t at = 0, size = 0; };
constexpr uint32_t tagOf(const char (&t)[5]) {
    return uint32_t(uint8_t(t[0])) << 24 | uint32_t(uint8_t(t[1])) << 16 | uint32_t(uint8_t(t[2])) << 8 | uint8_t(t[3]);
}

// stb_truetype trusts the file, so a damaged one is found here: every table
// must be inside it and have the sum it says, and the glyphs must fit theirs.
std::map<uint32_t, Table> soundTables(const std::vector<uint8_t>& file, std::string& why) {
    const Reader r{file};
    std::map<uint32_t, Table> tables;
    if (file.size() < 12 || (r.u32(0) != 0x00010000 && r.u32(0) != tagOf("true"))) {
        why = "not a TrueType font";
        return {};
    }
    const uint32_t count = r.u16(4);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t entry = 12 + size_t(i) * 16;
        const uint32_t tag = r.u32(entry);
        const Table t{r.u32(entry + 8), r.u32(entry + 12)};
        why = "damaged";
        if (t.at > file.size() || t.size > file.size() - t.at) return {};
        uint32_t sum = 0;
        for (size_t k = 0; k < t.size; k += 4)
            for (size_t b = 0; b < 4 && k + b < t.size; ++b) sum += uint32_t(file[t.at + k + b]) << (24 - 8 * b);
        if (tag == tagOf("head")) sum -= r.u32(t.at + 8);  // was set after the sum was taken
        if (sum != r.u32(entry + 4)) return {};
        tables[tag] = t;
    }
    why = "lacks a table";
    for (const uint32_t tag : {tagOf("cmap"), tagOf("glyf"), tagOf("head"), tagOf("hhea"), tagOf("hmtx"),
                               tagOf("loca"), tagOf("maxp")})
        if (!tables.count(tag)) return {};
    why = "damaged";
    const Table head = tables[tagOf("head")], loca = tables[tagOf("loca")], hmtx = tables[tagOf("hmtx")];
    const uint32_t glyphs = r.u16(tables[tagOf("maxp")].at + 4), metrics = r.u16(tables[tagOf("hhea")].at + 34);
    const uint32_t offsetSize = r.u16(head.at + 50) ? 4 : 2;
    if (r.u16(head.at + 18) == 0 || glyphs == 0 || metrics == 0 || metrics > glyphs ||
        hmtx.size < size_t(metrics) * 4 + size_t(glyphs - metrics) * 2 || loca.size < size_t(glyphs + 1) * offsetSize)
        return {};
    size_t last = 0;
    for (uint32_t g = 0; g <= glyphs; ++g) {
        const size_t at = offsetSize == 4 ? r.u32(loca.at + g * size_t(4)) : r.u16(loca.at + g * size_t(2)) * size_t(2);
        if (at < last || at > tables[tagOf("glyf")].size) return {};
        last = at;
    }
    why.clear();
    return tables;
}

// The position of a glyph in an OpenType coverage table, or -1.
int coverageIndex(const Reader& r, size_t at, uint32_t glyph) {
    const uint32_t count = r.u16(at + 2);
    if (r.u16(at) == 1) {
        for (uint32_t i = 0; i < count; ++i)
            if (r.u16(at + 4 + i * size_t(2)) == glyph) return int(i);
    } else if (r.u16(at) == 2) {
        for (uint32_t i = 0; i < count; ++i) {
            const size_t range = at + 4 + i * size_t(6);
            if (glyph >= r.u16(range) && glyph <= r.u16(range + 2)) return int(r.u16(range + 4) + glyph - r.u16(range));
        }
    }
    return -1;
}

// The glyph that takes this one's place by the font's "lnum" feature: the
// single substitutions (lookup type 1, also inside type 7) in its GSUB table.
uint32_t liningGlyph(const Reader& r, Table gsub, uint32_t glyph) {
    if (gsub.size < 10) return glyph;
    const size_t features = gsub.at + r.u16(gsub.at + 6), lookups = gsub.at + r.u16(gsub.at + 8);
    for (uint32_t f = 0; f < r.u16(features); ++f) {
        const size_t record = features + 2 + f * size_t(6);
        if (r.u32(record) != tagOf("lnum")) continue;
        const size_t feature = features + r.u16(record + 4);
        for (uint32_t l = 0; l < r.u16(feature + 2); ++l) {
            const uint32_t number = r.u16(feature + 4 + l * size_t(2));
            if (number >= r.u16(lookups)) continue;
            const size_t lookup = lookups + r.u16(lookups + 2 + number * size_t(2));
            for (uint32_t s = 0; s < r.u16(lookup + 4); ++s) {
                size_t sub = lookup + r.u16(lookup + 6 + s * size_t(2));
                uint32_t type = r.u16(lookup);
                if (type == 7) {  // "extension": the real one is elsewhere
                    type = r.u16(sub + 2);
                    sub += r.u32(sub + 4);
                }
                if (type != 1) continue;
                const int index = coverageIndex(r, sub + r.u16(sub + 2), glyph);
                if (index < 0) continue;
                if (r.u16(sub) == 1) return (glyph + r.u16(sub + 4)) & 0xFFFF;
                if (r.u16(sub) == 2 && uint32_t(index) < r.u16(sub + 4)) return r.u16(sub + 6 + size_t(index) * 2);
            }
        }
    }
    return glyph;
}

// The next character of UTF-8 text; a byte that isn't UTF-8 counts as U+FFFD.
uint32_t nextChar(const std::string& s, size_t& at) {
    const uint8_t c = uint8_t(s[at++]);
    if (c < 0x80) return c;
    const int more = c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 0;
    uint32_t v = c & (0x3Fu >> more);
    size_t end = at;
    for (int k = 0; k < more; ++k, ++end) {
        if (end >= s.size() || (uint8_t(s[end]) & 0xC0) != 0x80) return 0xFFFD;
        v = v << 6 | (uint8_t(s[end]) & 0x3F);
    }
    if (more == 0) return 0xFFFD;
    at = end;
    return v;
}

}  // namespace

struct UiFont::Impl {
    std::vector<uint8_t> file;
    stbtt_fontinfo info{};
    int figure[10] = {};  // the glyphs of 0..9

    int glyphOf(uint32_t c) const {
        return c >= '0' && c <= '9' ? figure[c - '0'] : stbtt_FindGlyphIndex(&info, int(c));
    }
    struct Placed { int glyph; double x; };
    // The glyphs, each with where it starts, and where the text ends.
    double lay(const std::string& words, int size, std::vector<Placed>* out) const {
        const double scale = double(stbtt_ScaleForMappingEmToPixels(&info, float(size)));
        double x = 0;
        int before = -1;
        for (size_t at = 0; at < words.size();) {
            const int glyph = glyphOf(nextChar(words, at));
            if (before >= 0) x += scale * stbtt_GetGlyphKernAdvance(&info, before, glyph);
            if (out) out->push_back({glyph, x});
            int advance = 0, bearing = 0;
            stbtt_GetGlyphHMetrics(&info, glyph, &advance, &bearing);
            x += scale * advance;
            before = glyph;
        }
        return x;
    }
};

UiFont::UiFont(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
UiFont::~UiFont() = default;

std::unique_ptr<UiFont> UiFont::load(std::vector<uint8_t> file, std::string& why) {
    std::map<uint32_t, Table> tables = soundTables(file, why);
    if (!why.empty()) return nullptr;
    auto impl = std::make_unique<Impl>();
    impl->file = std::move(file);
    if (!stbtt_InitFont(&impl->info, impl->file.data(), 0)) {
        why = "has no usable character map";
        return nullptr;
    }
    const uint32_t glyphs = uint32_t(impl->info.numGlyphs);
    for (int d = 0; d < 10; ++d) {
        const int plain = stbtt_FindGlyphIndex(&impl->info, '0' + d);
        const uint32_t lining = liningGlyph({impl->file}, tables[tagOf("GSUB")], uint32_t(plain));
        impl->figure[d] = lining < glyphs ? int(lining) : plain;
    }
    return std::unique_ptr<UiFont>(new UiFont(std::move(impl)));
}

int UiFont::width(const std::string& words, int size) const {
    return size > 0 ? int(std::ceil(impl_->lay(words, size, nullptr))) : 0;
}

UiFont::Line UiFont::draw(const std::string& words, int size) const {
    Line line;
    if (size <= 0) return line;
    std::vector<Impl::Placed> glyphs;
    impl_->lay(words, size, &glyphs);
    const float scale = stbtt_ScaleForMappingEmToPixels(&impl_->info, float(size));
    struct Box { int glyph, x0, y0, x1, y1; float shift; };
    std::vector<Box> boxes;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (const Impl::Placed& p : glyphs) {
        const int whole = int(std::floor(p.x));
        Box b{p.glyph, 0, 0, 0, 0, float(p.x - whole)};
        stbtt_GetGlyphBitmapBoxSubpixel(&impl_->info, p.glyph, scale, scale, b.shift, 0, &b.x0, &b.y0, &b.x1, &b.y1);
        if (b.x1 <= b.x0 || b.y1 <= b.y0) continue;
        b.x0 += whole;
        b.x1 += whole;
        const bool first = boxes.empty();
        x0 = first ? b.x0 : std::min(x0, b.x0);
        y0 = first ? b.y0 : std::min(y0, b.y0);
        x1 = first ? b.x1 : std::max(x1, b.x1);
        y1 = first ? b.y1 : std::max(y1, b.y1);
        boxes.push_back(b);
    }
    if (boxes.empty()) return line;
    line = {x0, y0, x1 - x0, y1 - y0, std::vector<uint8_t>(size_t(x1 - x0) * size_t(y1 - y0), 0)};
    for (const Box& b : boxes) {
        const int w = b.x1 - b.x0, h = b.y1 - b.y0;
        std::vector<uint8_t> one(size_t(w) * size_t(h), 0);
        stbtt_MakeGlyphBitmapSubpixel(&impl_->info, one.data(), w, h, w, scale, scale, b.shift, 0, b.glyph);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {  // neighbours may touch
                uint8_t& a = line.alpha[size_t(b.y0 - y0 + y) * size_t(line.w) + size_t(b.x0 - x0 + x)];
                const int c = one[size_t(y) * size_t(w) + size_t(x)];
                a = uint8_t(a + c - a * c / 255);
            }
    }
    return line;
}

}  // namespace rh
