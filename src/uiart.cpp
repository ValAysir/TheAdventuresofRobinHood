#include "uiart.h"

#include <algorithm>
#include <map>
#include <utility>

#include "report.h"

namespace rh {

namespace {

const char* groupName(UiGroup group) {
    static const char* const names[UI_GROUPS] = {"interface", "calendar", "panel", "pad view",
                                                 "pointer", "speech", "windows", "status screen"};
    return names[size_t(group)];
}

std::vector<UiPiece> makePieces() {
    using G = UiGroup;
    std::vector<UiPiece> all;
    auto plate = [&](std::vector<G> groups, int w, int h, int borderX, int borderY, std::vector<const char*> names) {
        for (const char* name : names) all.push_back({name, w, h, borderX, borderY, groups});
    };
    auto add = [&](std::vector<G> groups, int w, int h, std::vector<const char*> names) {
        plate(std::move(groups), w, h, 0, 0, std::move(names));
    };
    const std::vector<G> both = {G::Panel, G::Pad};
    plate({G::Base}, 240, 60, 24, 24, {"slip"});
    add({G::Calendar}, 44, 44, {"season-0", "season-1", "season-2", "season-3"});
    add({G::Panel}, 320, 1200, {"panel"});
    for (int i = 0; i < 18; ++i) {
        const std::string icon = std::string("icon-") + char('0' + i / 10) + char('0' + i % 10);
        for (const char* state : {"", "-grey", "-red"}) all.push_back({icon + state, 80, 96, 0, 0, both});
    }
    add(both, 100, 116, {"armed"});
    add(both, 24, 600, {"bar-blue", "bar-red"});
    add(both, 28, 24, {"tip-blue", "tip-red"});
    add(both, 120, 120, {"portrait", "portrait-red"});
    for (const char* name : {"portrait-hurt", "portrait-hurt-red", "portrait-weak", "portrait-weak-red"})
        all.push_back({name, 120, 120, 0, 0, both, true});
    add(both, 70, 90, {"purse"});
    add({G::Pad}, 116, 116, {"disc", "disc-red"});
    add({G::Pad, G::Windows}, 48, 48, {"button-a", "button-b"});
    add({G::Pad}, 48, 48, {"button-x", "button-y"});
    add({G::Pad, G::Windows}, 66, 48, {"tab"});
    add({G::Pad}, 66, 48, {"tab-on"});
    add({G::Pad}, 76, 54, {"coins"});
    add({G::Pad}, 160, 28, {"bar-pad"});
    add({G::Pad}, 120, 140, {"bracket", "bracket-armed"});
    add({G::Pointer}, 80, 96, {"pointer", "pointer-green"});
    plate({G::Speech}, 400, 100, 60, 24, {"scroll"});
    add({G::Speech}, 40, 200, {"tail"});
    plate({G::Windows}, 400, 400, 48, 48, {"window"});
    plate({G::Windows}, 200, 120, 20, 20, {"row", "row-on", "row-dim"});
    plate({G::Windows}, 100, 100, 12, 12, {"frame"});
    plate({G::Windows}, 160, 80, 16, 16, {"key", "key-on"});
    add({G::Status}, 1600, 1200, {"status"});
    plate({G::Status}, 60, 40, 6, 6, {"status-bar"});
    plate({G::Status}, 100, 100, 16, 16, {"status-on"});
    return all;
}

bool isIn(const UiPiece& piece, UiGroup group) {
    return std::find(piece.groups.begin(), piece.groups.end(), group) != piece.groups.end();
}

}  // namespace

const std::vector<UiPiece>& uiPieces() {
    static const std::vector<UiPiece> all = makePieces();
    return all;
}

const UiPiece* UiArt::piece(const std::string& name) {
    static const std::map<std::string, const UiPiece*> byName = [] {
        std::map<std::string, const UiPiece*> m;
        for (const UiPiece& p : uiPieces()) m[p.name] = &p;
        return m;
    }();
    const auto found = byName.find(name);
    return found == byName.end() ? nullptr : found->second;
}

bool UiArt::has(UiGroup group) {
    if (!pack_.hasUi()) return false;  // an older pack: nothing to say about it
    if (group != UiGroup::Base && group != UiGroup::Pointer && !has(UiGroup::Base)) return false;
    State& state = state_[size_t(group)];
    if (state == State::Unknown) state = check(group) ? State::On : State::Off;
    return state == State::On;
}

bool UiArt::check(UiGroup group) {
    auto missing = [&](const std::string& file) {
        logLine((std::string("Art pack: there is no ui/") + file + ", using the original " + groupName(group)).c_str());
        return false;
    };
    // The names first: that is quick, and a group often lacks more than one.
    if (group == UiGroup::Base && !pack_.hasUiFont()) return missing("font.ttf");
    for (const UiPiece& p : uiPieces())
        if (isIn(p, group) && !p.optional && !pack_.hasUi(p.name)) return missing(p.name + ".png");
    if (group == UiGroup::Base && !font()) return false;
    for (const UiPiece& p : uiPieces())
        if (isIn(p, group) && !good_.count(&p) && !image(p) && !p.optional) return false;
    return true;
}

const Image* UiArt::image(const UiPiece& piece) {
    const Image* const img = pack_.ui(piece.name, piece.w, piece.h);
    if (img) {
        good_.insert(&piece);
    } else {
        good_.erase(&piece);
        if (!piece.optional)
            for (const UiGroup group : piece.groups) state_[size_t(group)] = State::Off;
    }
    return img;
}

const UiFont* UiArt::font() {
    if (!fontTried_) {
        fontTried_ = true;
        std::vector<uint8_t> file = pack_.uiFont();
        if (!file.empty()) {
            std::string why;
            font_ = UiFont::load(std::move(file), why);
            if (!font_) logLine(("Art pack: ui/font.ttf: " + why + ", using the original interface").c_str());
        }
    }
    return font_.get();
}

}  // namespace rh
