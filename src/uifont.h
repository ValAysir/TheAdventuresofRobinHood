// The interface's typeface: measures lines of text and turns them into
// pictures, once each; UiDraw keeps those. Figures are the font's lining ones,
// as tall as capitals, if it has them (its OpenType feature "lnum"). No SDL here.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rh {

class UiFont {
public:
    // nullptr, and why, if the file isn't a sound TrueType font.
    static std::unique_ptr<UiFont> load(std::vector<uint8_t> file, std::string& why);
    ~UiFont();

    // Words are UTF-8. size: the em in pixels.
    int width(const std::string& words, int size) const;  // from its start to where more text would go on
    struct Line {
        int left = 0, top = 0;  // of the picture, from the start of the text on its baseline
        int w = 0, h = 0;       // 0: nothing to see
        std::vector<uint8_t> alpha;
    };
    Line draw(const std::string& words, int size) const;

private:
    struct Impl;
    explicit UiFont(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace rh
