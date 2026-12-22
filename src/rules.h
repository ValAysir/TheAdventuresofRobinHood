// Parser for the *RULES.PRG game-logic files (ERULES = English, FRULES = French,
// GRULES = German, IRULES = Italian). Section order follows ISOVGA.EXE 0080:3BF9.
// See docs/ENGINE.md for what is known about the rule bytecode.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "assets.h"

namespace rh {

struct RuleCharacter {
    uint16_t x = 0, y = 0;     // map cell; engine uses cell*8+4 internally. 0xFFFF = not placed
    uint8_t  height = 0;       // DS:00A9[i] z above ground (stored as a word in the file)
    uint16_t baseFrame = 0;    // DS:0261[i] first sprite frame, 0xFFFF = invisible
    // DS: F9 parent, 121 parent offset, 149 height offset, 2D9 facing frame offset,
    //     D1 direction, 301, 171, 14D1 script, 14F9, 1521
    std::array<uint8_t, 10> attrs{};
    uint8_t parent() const { return attrs[0]; }       // 0xFF = free-standing
    int8_t parentOffset() const { return int8_t(attrs[1]); }
    uint8_t parentHeight() const { return attrs[2]; }
    uint8_t facingOffset() const { return attrs[3]; }
    uint8_t direction() const { return attrs[4]; }
    std::array<uint8_t, 32> tableA{}; // -> DS:0FD1 + i*32
    std::array<uint8_t, 32> tableB{}; // -> DS:1599 + i*32
    uint8_t scriptIndex() const { return attrs[7]; }  // 0xFF = none
};

struct RulesFile {
    uint16_t header = 0;
    Bytes block2176;                  // first data block (layout TBD)
    std::vector<RuleCharacter> characters;
    Bytes block217E, block217A;
    std::vector<uint16_t> initRules;   // run once at start   (DS:2184)
    std::vector<uint16_t> eventRules;  // run on events       (DS:2188)
    std::vector<uint16_t> scriptOffsets;  // per-script byte offsets into `scripts` (DS:2192)
    Bytes scripts;                     // character rule scripts (DS:218C)
    std::array<uint8_t, 60> block223D{};
    std::vector<std::string> strings;  // language-specific strings
    struct Quad { uint16_t a, b, c, d; };
    std::vector<Quad> table227B;
    uint16_t w2768 = 0;
    std::array<uint8_t, 20> b27BA{};
    std::array<uint16_t, 20> w276A{}, w2792{};
    std::array<uint8_t, 20> keymap{};  // ASCII letters for in-game prompts

    // Rule streams are 16-bit words: condition ids (>=1000 = negated), then
    // 0xFFF8, then action ids, ending at 0xFFF7. 0xFFF6 ends the list.
    static constexpr uint16_t END_LIST = 0xFFF6, END_RULE = 0xFFF7, THEN = 0xFFF8;
};

RulesFile loadRules(const DataDir& dir, char language);  // 'E','F','G','I'

}  // namespace rh
