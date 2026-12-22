// Microsoft EXEPACK unpacker (ISOVGA.EXE is packed with it). Same algorithm as
// tools/unexepack.py, run at start-up so the original EXE is used directly.
#pragma once
#include <cstdint>
#include <vector>

#include "assets.h"

namespace rh::recomp {

struct UnpackedExe {
    Bytes image;  // load module as DOS would see it after unpacking
    uint16_t cs = 0, ip = 0, ss = 0, sp = 0;
    std::vector<std::pair<uint16_t, uint16_t>> relocs;  // seg, off
};

UnpackedExe unpackExe(const Bytes& exe);  // throws if not an EXEPACK'd MZ

}  // namespace rh::recomp
