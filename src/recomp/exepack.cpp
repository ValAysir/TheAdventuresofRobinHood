#include "recomp/exepack.h"

#include <stdexcept>

namespace rh::recomp {

static uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

UnpackedExe unpackExe(const Bytes& exe) {
    if (exe.size() < 0x40 || exe[0] != 'M' || exe[1] != 'Z') throw std::runtime_error("not an MZ executable");
    const uint16_t lastPage = le16(&exe[2]), pages = le16(&exe[4]), hdrParas = le16(&exe[8]);
    const uint16_t hdrCs = le16(&exe[0x16]);
    const size_t hdr = size_t(hdrParas) * 16;
    const size_t size = size_t(pages - 1) * 512 + (lastPage ? lastPage : 512);
    if (size > exe.size() || hdr >= size) throw std::runtime_error("truncated executable");
    Bytes img(exe.begin() + hdr, exe.begin() + size);

    const size_t hp = size_t(hdrCs) * 16;
    if (hp + 18 > img.size() || img[hp + 16] != 'R' || img[hp + 17] != 'B')
        throw std::runtime_error("executable is not EXEPACK-compressed");
    UnpackedExe u;
    u.ip = le16(&img[hp]);
    u.cs = le16(&img[hp + 2]);
    u.sp = le16(&img[hp + 8]);
    u.ss = le16(&img[hp + 10]);
    const uint16_t destParas = le16(&img[hp + 12]), skip = le16(&img[hp + 14]);

    size_t src = hp - size_t(skip - 1) * 16;
    Bytes buf(std::max<size_t>(size_t(destParas) * 16, src), 0);
    std::copy(img.begin(), img.begin() + src, buf.begin());
    size_t dst = size_t(destParas) * 16;
    for (int k = 0; k < 16 && src > 0 && buf[src - 1] == 0xFF; ++k) --src;
    for (;;) {
        if (src < 3) throw std::runtime_error("EXEPACK stream corrupt");
        const uint8_t cmd = buf[src - 1];
        const size_t len = size_t(buf[src - 3] | (buf[src - 2] << 8));
        src -= 3;
        if ((cmd & 0xFE) == 0xB0) {
            const uint8_t v = buf[--src];
            if (len > dst) throw std::runtime_error("EXEPACK fill overflow");
            dst -= len;
            std::fill(buf.begin() + long(dst), buf.begin() + long(dst + len), v);
        } else if ((cmd & 0xFE) == 0xB2) {
            if (len > src || len > dst) throw std::runtime_error("EXEPACK copy overflow");
            src -= len;
            dst -= len;
            std::copy_backward(buf.begin() + long(src), buf.begin() + long(src + len), buf.begin() + long(dst + len));
        } else {
            throw std::runtime_error("EXEPACK: bad command");
        }
        if (cmd & 1) break;
    }

    // Relocation table follows the "Packed file is corrupt" message.
    const char* tag = "corrupt";
    size_t p = hp;
    for (; p + 7 < img.size(); ++p)
        if (std::equal(tag, tag + 7, img.begin() + long(p))) break;
    p += 7;
    for (int seg = 0; seg < 16 && p + 2 <= img.size(); ++seg) {
        const uint16_t n = le16(&img[p]);
        p += 2;
        for (uint16_t k = 0; k < n && p + 2 <= img.size(); ++k, p += 2) u.relocs.push_back({uint16_t(seg * 0x1000), le16(&img[p])});
    }
    u.image = std::move(buf);
    return u;
}

}  // namespace rh::recomp
