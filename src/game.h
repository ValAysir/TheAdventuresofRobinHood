// Top-level game state machine. Milestone 1: title -> world viewer inside the
// original screen frame, aerial map, pause screen and a picture gallery, all
// driven by keyboard or controller. The rule interpreter (rules.h) plugs in
// here in milestone 2.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "assets.h"
#include "input.h"
#include "iso.h"
#include "rules.h"
#include "video.h"

namespace rh {

class Game {
public:
    enum class State { Title, World, Aerial, Paused, Gallery, Quit };

    Game(DataDir dir, char language);
    void start(State s = State::Title);
    void tick(Input& in);          // fixed 50 Hz, as the original PIT timer
    void render(Video& v);
    bool running() const { return state_ != State::Quit; }
    void requestQuit() { state_ = State::Quit; }

    // For headless testing / screenshots.
    void setCamera(int x, int y);  // top-left map cell, clamped
    void setSeason(int s);

private:
    void enter(State s);
    void showPicture(Video& v, const Picture& p);

    DataDir dir_;
    char language_;
    State state_ = State::Title;

    Picture title_, frame_, aerial_, pause_;
    std::vector<std::pair<std::string, Picture>> gallery_;
    size_t galleryIndex_ = 0;
    std::array<CubeSet, 4> cubes_;
    SpriteSheet men_, men2_, ideograms_;
    IsoMap map_;
    RulesFile rules_;
    IsoView view_;
    std::vector<ViewCharacter> viewChars_;
    void buildViewCharacters();

    int season_ = 0;
    int camX_ = 0, camY_ = 0;  // top-left cell of the 8x8 view
    int ticks_ = 0;
    int updateCountdown_ = 0;  // DS:2205: game update every 11th 50 Hz tick
    int animPhase_ = 0;        // DS:2204
    int moveRepeat_ = 0;
};

}  // namespace rh
