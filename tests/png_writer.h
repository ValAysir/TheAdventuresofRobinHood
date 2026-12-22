// Writes small PNGs for the tests, uncompressed, so no library is needed.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace png {

using Bytes = std::vector<uint8_t>;

inline void put32(Bytes& out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(v >> shift));
}

inline void putChunk(Bytes& out, const char* type, const Bytes& data) {
    put32(out, uint32_t(data.size()));
    Bytes body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    out.insert(out.end(), body.begin(), body.end());
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : body) {
        crc ^= b;
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0);
    }
    put32(out, ~crc);
}

// colourType as in the PNG header: 0 grey, 2 RGB, 3 palette, 6 RGBA. samples:
// the rows one after another as the file stores them. palette: RGBA entries.
inline Bytes encode(int w, int h, int bitDepth, int colourType, const Bytes& samples,
                    const std::vector<std::array<uint8_t, 4>>& palette = {}) {
    Bytes out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    Bytes header;
    put32(header, uint32_t(w));
    put32(header, uint32_t(h));
    for (int v : {bitDepth, colourType, 0, 0, 0}) header.push_back(uint8_t(v));
    putChunk(out, "IHDR", header);
    if (!palette.empty()) {
        Bytes colours, alphas;
        for (const auto& c : palette) {
            colours.insert(colours.end(), c.begin(), c.begin() + 3);
            alphas.push_back(c[3]);
        }
        putChunk(out, "PLTE", colours);
        putChunk(out, "tRNS", alphas);
    }
    const size_t row = samples.size() / size_t(h);
    Bytes raw;
    for (size_t y = 0; y < size_t(h); ++y) {
        raw.push_back(0);  // no filter
        raw.insert(raw.end(), samples.begin() + std::ptrdiff_t(y * row), samples.begin() + std::ptrdiff_t((y + 1) * row));
    }
    Bytes z = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (size_t at = 0; at < raw.size();) {
        const size_t n = raw.size() - at < 65535 ? raw.size() - at : 65535;
        z.push_back(at + n == raw.size());  // the last block?
        for (size_t v : {n, ~n}) {
            z.push_back(uint8_t(v));
            z.push_back(uint8_t(v >> 8));
        }
        for (const size_t end = at + n; at < end; ++at) {
            z.push_back(raw[at]);
            a = (a + raw[at]) % 65521;
            b = (b + a) % 65521;
        }
    }
    put32(z, (b << 16) | a);
    putChunk(out, "IDAT", z);
    putChunk(out, "IEND", {});
    return out;
}

// Creates the file's folders too.
inline void save(const std::filesystem::path& path, const Bytes& file) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(file.data()), std::streamsize(file.size()));
}

}  // namespace png
