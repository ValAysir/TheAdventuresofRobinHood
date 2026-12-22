// Unified input: keyboard and any SDL game controller map to the same actions.
// The original game used keyboard/joystick (8 directions + fire) and the mouse
// for the icon bar; this layer exposes those as abstract actions so the game
// code never sees raw devices.
#pragma once
#include <SDL.h>

#include <array>
#include <vector>

namespace rh {

enum class Action {
    Up, Down, Left, Right,
    Fire,      // shoot / use (original: fire button)
    Action2,   // secondary / talk (original: second key)
    IconPrev, IconNext, IconUse,  // icon bar, replaces the mouse
    Pause, Map, Menu,
    SeasonPrev, SeasonNext,       // viewer only
    Count
};

class Input {
public:
    void init();
    void shutdown();
    void beginFrame();                 // call after each tick: clears edge state
    void handleEvent(const SDL_Event& e);

    bool held(Action a) const { return cur_[idx(a)]; }
    bool pressed(Action a) const { return cur_[idx(a)] && !prev_[idx(a)]; }
    // 8-way direction from d-pad / stick / keys: dx,dy in {-1,0,1}
    void direction(int& dx, int& dy) const;
    void rumble(float strength, int ms);
    bool hasController() const { return !pads_.empty(); }

private:
    static size_t idx(Action a) { return static_cast<size_t>(a); }
    void openController(int deviceIndex);
    void recompute();

    std::vector<SDL_GameController*> pads_;
    std::array<bool, size_t(Action::Count)> cur_{}, prev_{}, keys_{}, buttons_{};
    int axisX_ = 0, axisY_ = 0;
};

}  // namespace rh
